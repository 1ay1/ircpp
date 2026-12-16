#pragma once
// app/bouncer.hpp — "Stay online": what the window does
//
// The check (a probe) is one short connection of its own, apart from the
// client: CAP LS, then PASS/NICK/USER, and it reads what comes back:
//
//   soju      its CAP list has soju.im/bouncer-networks; logged in, it is
//             asked for its networks (BOUNCER LISTNETWORKS) and, on Connect,
//             to add the new ones (BOUNCER ADDNETWORK)
//   ZNC       it answers CAP as irc.znc.in; its networks come from
//             *status ListNetworks
//   persist   a network that keeps you on (Ergo: draft/persistence)
//   plain     any other server: not a bouncer
//
// A wrong password is 464 or 904; a certificate that can't be checked is
// the link's own error, and the window offers to trust it.
//
// Everything here is a function of the Model; the program owns the link's
// subscription (msg::BncProbe) and the clock (msg::BncTick).

#include "model.hpp"
#include "network_windows.hpp"

#include <ircpp/irc/message.hpp>

#include <algorithm>
#include <charconv>
#include <format>
#include <string>
#include <vector>

namespace ircpp::app::bnc {

using Goal = BouncerSetup::Goal;
using ui::BncStatus;

/// Popular networks to offer adding on a soju (name, address).
inline constexpr std::pair<std::string_view, std::string_view> popular[] = {
    {"Libera.Chat", "irc.libera.chat"}, {"OFTC", "irc.oftc.net"}, {"EFnet", "irc.efnet.org"}, {"IRCnet", "open.ircnet.net"},
    {"Rizon", "irc.rizon.net"}, {"hackint", "irc.hackint.org"}, {"Snoonet", "irc.snoonet.org"}, {"Undernet", "irc.undernet.org"},
};

struct Address {
    std::string host;
    std::uint16_t port = 6697;
    bool tls = true;
};

/// "bnc.example.org", "bnc.example.org:6697", "irc://host:6667" (no TLS),
/// "ircs://host". Port 6667 means no TLS unless ircs:// says so.
[[nodiscard]] inline std::optional<Address> parse_address(std::string_view s) {
    while (!s.empty() && s.front() == ' ') s.remove_prefix(1);
    while (!s.empty() && s.back() == ' ') s.remove_suffix(1);
    Address a;
    bool scheme_tls = false, scheme_plain = false;
    if (s.starts_with("ircs://")) { s.remove_prefix(7); scheme_tls = true; }
    else if (s.starts_with("irc://")) { s.remove_prefix(6); scheme_plain = true; }
    while (!s.empty() && s.back() == '/') s.remove_suffix(1);
    if (s.empty()) return std::nullopt;
    // [2001:db8::1]:6697 or a bare IPv6 address
    if (s.starts_with('[')) {
        const auto close = s.find(']');
        if (close == std::string_view::npos || close == 1) return std::nullopt;
        a.host = std::string{s.substr(1, close - 1)};
        if (close + 1 < s.size()) {
            if (s[close + 1] != ':') return std::nullopt;
            int p = 0;
            const auto [ptr, ec] = std::from_chars(s.data() + close + 2, s.data() + s.size(), p);
            if (ec != std::errc{} || ptr != s.data() + s.size() || p <= 0 || p > 65535) return std::nullopt;
            a.port = static_cast<std::uint16_t>(p);
        }
        a.tls = scheme_tls || (!scheme_plain && a.port != 6667);
        return a;
    }
    if (std::ranges::count(s, ':') > 1) { a.host = std::string{s}; a.tls = !scheme_plain; return a; }
    std::string_view host = s;
    if (const auto colon = s.rfind(':'); colon != std::string_view::npos && s.find(':') == colon) {
        int p = 0;
        const auto [ptr, ec] = std::from_chars(s.data() + colon + 1, s.data() + s.size(), p);
        if (ec != std::errc{} || ptr != s.data() + s.size() || p <= 0 || p > 65535) return std::nullopt;
        a.port = static_cast<std::uint16_t>(p);
        host = s.substr(0, colon);
    }
    if (host.empty() || host.find_first_of(" /@") != std::string_view::npos) return std::nullopt;
    if (host.find('.') == std::string_view::npos && host != "localhost") return std::nullopt;
    a.host = std::string{host};
    a.tls = scheme_tls || (!scheme_plain && a.port != 6667);
    if (scheme_plain && a.port == 6697 && s.rfind(':') == std::string_view::npos) a.port = 6667;
    return a;
}

[[nodiscard]] inline std::string address_text(const Address& a) { return std::format("{}:{}", a.host, a.port); }

/// The window's own check: the probe is over.
inline void stop(BouncerSetup& b) {
    if (b.link) b.link->close();
    b.link.reset();
    b.goal = Goal::none;
}

/// A soju attribute value, escaped as message tags are.
[[nodiscard]] inline std::string attr_escape(std::string_view v) {
    std::string out;
    for (char c : v) {
        switch (c) {
            case ';': out += "\\:"; break;
            case ' ': out += "\\s"; break;
            case '\\': out += "\\\\"; break;
            case '\r': out += "\\r"; break;
            case '\n': out += "\\n"; break;
            default: out += c;
        }
    }
    return out;
}
[[nodiscard]] inline std::string attr_unescape(std::string_view v) {
    std::string out;
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (v[i] != '\\' || i + 1 == v.size()) { out += v[i]; continue; }
        const char n = v[++i];
        out += n == ':' ? ';' : n == 's' ? ' ' : n == 'r' ? '\r' : n == 'n' ? '\n' : n;
    }
    return out;
}

/// Start talking to `a`: a login check, a network check, or adding networks.
inline void start(Model& m, Goal goal, const Address& a) {
    BouncerSetup& b = m.tools.bnc;
    stop(b);
    b.goal = goal;
    ++b.gen;
    b.started = b.last_line = core::Clock::now();
    b.soju = b.znc = b.persist = b.welcomed = b.listing = b.done = false;
    b.batch.clear();
    b.found.clear();
    b.answered = 0;
    b.add_errors.clear();
    b.znc_borders = 0;
    b.why.clear();
    b.probe_nick = std::format("ircpp{}", 1000 + b.gen % 9000);
    b.link = std::make_shared<net::Link>(net::Endpoint{a.host, a.port, a.tls, !(goal != Goal::persist && b.v.trust)});
    const std::string where = std::format("{}:{}{}", a.host, a.port, a.tls ? " (encrypted)" : "");
    if (goal == Goal::persist) { b.v.pstatus = BncStatus::wait; b.v.pstatus_text = "Checking whether " + where + " can keep you online\u2026"; }
    else if (goal == Goal::add) { b.v.status = BncStatus::wait; b.v.status_text = "Adding the networks on your bouncer\u2026"; }
    else { b.v.status = BncStatus::wait; b.v.status_text = "Checking " + where + "\u2026"; }
}

/// A probe failed (`why`, in words).
inline void fail(Model& m, std::string why) {
    BouncerSetup& b = m.tools.bnc;
    const Goal g = b.goal;
    stop(b);
    b.why = why;
    if (g == Goal::persist) { b.v.pstatus = BncStatus::no; b.v.pstatus_text = std::move(why); return; }
    b.v.status = BncStatus::no;
    b.v.status_text = std::move(why);
    b.v.busy = false;
    b.v.can_next = false;
}

/// The link's own reason for closing, as something a person can act on.
[[nodiscard]] inline std::string explain_close(BouncerSetup& b, std::string_view reason) {
    const auto has = [&](std::string_view w) { return reason.find(w) != std::string_view::npos; };
    if (has("certificate")) {
        b.v.cert_bad = true;
        std::string what = has("self") || has("issuer") || has("unable to get") ? "it's self-signed, or from an authority this computer doesn't know"
                         : has("hostname") || has("mismatch") ? "it's for a different name than this address"
                         : has("expired") ? "it has expired" : "it isn't valid";
        return "Its certificate can't be checked: " + what + ". Fine for your own bouncer with a self-made certificate; "
               "otherwise someone could be listening in.";
    }
    if (has("wrong version") || has("packet length") || has("unexpected eof") || has("record layer"))
        return "It doesn't speak TLS on that port. Write irc:// in front of the address for a plain connection.";
    if (has("can't resolve")) return "That name doesn't resolve. Check the address.";
    if (has("can't connect")) return "Nothing answers at that address and port.";
    if (has("timed out")) return "No answer within 15 seconds.";
    return std::string{"The connection closed: "} + std::string{reason} + ".";
}

/// The check worked: say what it found.
inline void succeed(Model& m) {
    BouncerSetup& b = m.tools.bnc;
    const Goal g = b.goal;
    if (b.link) b.link->send("QUIT");
    stop(b);
    b.done = g == Goal::add;   // the bouncer has added the networks
    if (g == Goal::persist) {
        if (b.persist) { b.v.pstatus = BncStatus::ok; b.v.pstatus_text = "This network can keep you online. Give your account on it and Connect."; }
        else {
            b.v.pstatus = BncStatus::no;
            b.v.pstatus_text = "This network can't keep you online by itself; you'd need a bouncer for it. "
                               "Go back and pick \"I have a bouncer\".";
        }
        return;
    }
    if (g == Goal::add) return;   // apply() picks it up
    if (b.soju || b.znc) {
        b.v.kind = b.soju ? "soju" : "znc";
        std::string t = std::format("That's {}, and the password is right.", b.soju ? "soju" : "ZNC");
        if (!b.found.empty()) {
            std::string list;
            for (const auto& n : b.found) list += (list.empty() ? "" : ", ") + n;
            t += std::format(" It's on {} network{}: {}.", b.found.size(), b.found.size() == 1 ? "" : "s", list);
        }
        if (b.v.cert_bad && b.v.trust) t += " Its certificate is trusted because you said so.";
        b.v.status = BncStatus::ok;
        b.v.status_text = std::move(t);
        b.v.can_next = true;
    } else if (b.persist) {
        b.v.status = BncStatus::no;
        b.v.status_text = "That's an IRC network, not a bouncer. But it can keep you online by itself: "
                          "go back and pick \"Keep me online on my network\".";
    } else {
        b.v.status = BncStatus::no;
        b.v.status_text = "That's a plain IRC server, not a bouncer. Check the address and port.";
    }
}

/// What the probe sends once it's in: the networks it wants to know, the
/// ones it was asked to add.
inline void after_welcome(BouncerSetup& b) {
    b.welcomed = true;
    if (b.goal == Goal::add) {
        for (const std::string& l : b.todo) b.link->send(l);
        return;
    }
    if (b.soju) { b.listing = true; b.link->send("BOUNCER LISTNETWORKS"); }
    else if (b.znc) { b.listing = true; b.link->send("PRIVMSG *status :ListNetworks"); }
}

/// One line from the probe's server.
inline void on_line(Model& m, std::string_view raw) {
    BouncerSetup& b = m.tools.bnc;
    if (!b.link) return;
    b.last_line = core::Clock::now();
    const auto parsed = irc::parse(raw);
    if (!parsed) return;
    const irc::Message& msg = *parsed;
    const std::string_view cmd = msg.command;
    const auto param = [&](std::size_t i) { return msg.param(i); };
    if (cmd == "PING") { b.link->send("PONG :" + std::string{param(0)}); return; }
    if (cmd == "CAP") {
        const std::string_view sub = param(1);
        if (sub == "LS") {
            const bool more = param(2) == "*";
            const std::string_view caps = more ? param(3) : param(2);
            if (msg.source.nick == "irc.znc.in") b.znc = true;
            if (caps.find("soju.im/bouncer-networks") != std::string_view::npos) b.soju = true;
            if (caps.find("draft/persistence") != std::string_view::npos) b.persist = true;
            if (more) return;
            if (b.goal == Goal::persist) { succeed(m); return; }
            if (b.soju) b.link->send("CAP REQ :soju.im/bouncer-networks batch");
            else b.link->send("CAP END");
        } else if (sub == "ACK" || sub == "NAK") {
            b.link->send("CAP END");
        }
        return;
    }
    if (cmd == "001") {
        after_welcome(b);
        if (!b.listing && b.goal == Goal::login) succeed(m);
        return;
    }
    if (cmd == "464" || cmd == "904") { fail(m, "The user name or password is wrong."); return; }
    if (cmd == "433" && !b.welcomed) { b.link->send("NICK " + b.probe_nick + "_"); return; }
    if (cmd == "ERROR") { fail(m, std::string{"It said: "} + std::string{param(0)}); return; }
    // soju: its networks, in a batch
    if (cmd == "BATCH") {
        const std::string_view ref = param(0);
        if (ref.starts_with('+') && param(1) == "soju.im/bouncer-networks") b.batch = std::string{ref.substr(1)};
        else if (ref.starts_with('-') && ref.substr(1) == b.batch && b.listing) { b.listing = false; succeed(m); }
        return;
    }
    if (cmd == "BOUNCER") {
        const std::string_view sub = param(0);
        if (sub == "NETWORK" && b.listing) {
            // BOUNCER NETWORK <id> <attrs>: the name is name=...
            const std::string_view attrs = param(2);
            for (std::size_t at = 0; at < attrs.size();) {
                std::size_t end = attrs.find(';', at);
                if (end == std::string_view::npos) end = attrs.size();
                const std::string_view kv = attrs.substr(at, end - at);
                if (kv.starts_with("name=")) b.found.push_back(attr_unescape(kv.substr(5)));
                at = end + 1;
            }
            if (b.batch.empty()) b.last_line = core::Clock::now();   // no batch: the tick ends the listing
        } else if (sub == "ADDNETWORK" && b.goal == Goal::add) {
            if (++b.answered >= b.todo.size()) succeed(m);
        }
        return;
    }
    if (cmd == "FAIL" && param(0) == "BOUNCER" && b.goal == Goal::add) {
        b.add_errors.emplace_back(msg.params.empty() ? std::string{} : msg.params.back());
        if (++b.answered >= b.todo.size()) succeed(m);
        return;
    }
    // ZNC: *status ListNetworks, a table: | Network | OnIRC | ... |
    if (cmd == "PRIVMSG" && b.znc && b.listing && msg.source.nick == "*status") {
        const std::string_view text = param(1);
        if (text.starts_with('+')) {
            if (++b.znc_borders >= 3) { b.listing = false; succeed(m); }
        } else if (text.starts_with('|')) {
            std::string_view cell = text.substr(1);
            cell = cell.substr(0, cell.find('|'));
            while (!cell.empty() && cell.front() == ' ') cell.remove_prefix(1);
            while (!cell.empty() && cell.back() == ' ') cell.remove_suffix(1);
            if (!cell.empty() && cell != "Network") b.found.emplace_back(cell);
        } else if (text.find("no networks") != std::string_view::npos) {
            b.listing = false;
            succeed(m);
        }
    }
}

/// The probe's link opened: introduce ourselves.
inline void on_open(Model& m) {
    BouncerSetup& b = m.tools.bnc;
    if (!b.link) return;
    b.link->send("CAP LS 302");
    if (b.goal == Goal::persist) {
        b.link->send("NICK " + b.probe_nick);
        b.link->send("USER ircpp 0 * :ircpp check");
        return;
    }
    const std::string user = b.v.user.empty() ? b.probe_nick : b.v.user;
    if (!b.v.password.empty()) b.link->send("PASS " + b.v.password);
    b.link->send("NICK " + b.probe_nick);
    b.link->send("USER " + user + " 0 * :ircpp");
}

inline void on_close(Model& m, std::string_view reason) {
    BouncerSetup& b = m.tools.bnc;
    if (!b.link) return;
    if (b.welcomed && b.listing) { b.listing = false; succeed(m); return; }   // closed after it let us in: good enough
    fail(m, explain_close(b, reason));
}

/// Every quarter second while the window is open: start the check a moment
/// after the last key, give up after 15 seconds, end an unbatched listing.
inline void tick(Model& m) {
    BouncerSetup& b = m.tools.bnc;
    const auto now = core::Clock::now();
    using namespace std::chrono_literals;
    if (b.dirty && b.v.step == 1 && now - b.edited >= 700ms) {
        b.dirty = false;
        const auto a = parse_address(b.v.host);
        if (a && !b.v.user.empty() && !b.v.password.empty()) start(m, Goal::login, *a);
    }
    if (b.link && now - b.started >= 15s) fail(m, "No answer within 15 seconds.");
    if (b.link && b.listing && b.batch.empty() && !b.found.empty() && now - b.last_line >= 2s) { b.listing = false; succeed(m); }
}

/// After every update: the window's lists from the model, and whether what
/// was typed still matches what was checked.
inline void refresh(Model& m) {
    BouncerSetup& b = m.tools.bnc;
    ui::StayOnline& v = b.v;
    // your bouncers: the entries that go through one, by bouncer
    std::vector<ui::BncMine> mine;
    for (const core::NetworkConfig& n : m.networks) {
        if (n.bouncer.empty()) continue;
        auto it = std::ranges::find(mine, n.bouncer, &ui::BncMine::host);
        if (it == mine.end()) { mine.push_back({n.bouncer, {}, 0, false}); it = mine.end() - 1; }
        it->nets.push_back(n.name);
        for (const core::Server& s : m.client.servers())
            if (s.cfg.name == n.name && s.state != core::LinkState::offline) ++it->online;
    }
    for (ui::BncMine& x : mine)
        if (const auto old = std::ranges::find(v.mine, x.host, &ui::BncMine::host); old != v.mine.end()) x.forget_armed = old->forget_armed;
    v.mine = std::move(mine);
    v.pnets.clear();
    for (const core::NetworkConfig& n : m.networks)
        if (n.bouncer.empty()) v.pnets.push_back(n.name);
    if (v.step != 1) return;
    const std::string sig = v.host + '\n' + v.user + '\n' + v.password + '\n' + (v.trust ? "1" : "0");
    if (sig == b.sig) return;
    b.sig = sig;
    if (b.goal == Goal::login) stop(b);
    v.can_next = false;
    v.kind.clear();
    b.dirty = true;
    b.edited = core::Clock::now();
    const auto a = parse_address(v.host);
    if (!a) {
        b.dirty = false;
        v.cert_bad = false;
        v.status = v.host.empty() ? BncStatus::none : BncStatus::no;
        v.status_text = v.host.empty() ? "" : "That doesn't look like an address: a name like bnc.example.org, maybe with :port.";
    } else if (v.user.empty() || v.password.empty()) {
        b.dirty = false;
        v.status = BncStatus::wait;
        v.status_text = "Fill in your user name and password on the bouncer.";
    } else {
        v.status = BncStatus::wait;
        v.status_text = std::format("Checking {}:{}{}\u2026", a->host, a->port, a->tls ? " (encrypted)" : "");
    }
}

/// The networks page, from what the check found.
inline void fill_networks(Model& m) {
    BouncerSetup& b = m.tools.bnc;
    ui::StayOnline& v = b.v;
    v.nets.clear();
    const auto lower = [](std::string s) { for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return s; };
    const auto have = [&](std::string_view name) {
        return std::ranges::any_of(v.nets, [&](const ui::BncNet& n) { return lower(n.name) == lower(std::string{name}); });
    };
    for (const std::string& f : b.found) v.nets.push_back({f, {}, true, true});
    if (v.kind != "soju") return;
    for (const auto& [name, host] : popular) {
        if (have(name)) continue;
        // ticked: the ones you connect to now
        bool use = false;
        for (const core::NetworkConfig& n : m.networks)
            if (n.bouncer.empty() && (lower(n.name) == lower(std::string{name}) || n.host == host) && (n.autoconnect || n.favourite)) use = true;
        v.nets.push_back({std::string{name}, std::string{host}, false, use});
    }
}

/// The entry for one network through the bouncer.
[[nodiscard]] inline core::NetworkConfig entry_for(const BouncerSetup& b, const Address& a, std::string_view net) {
    core::NetworkConfig n;
    n.name = std::format("{} (bouncer)", net);
    n.host = a.host;
    n.port = a.port;
    n.tls = a.tls;
    n.verify_tls = !b.v.trust;
    n.bouncer = address_text(a);
    n.autoconnect = true;
    const std::string login = b.v.user + (net.empty() ? "" : "/" + std::string{net});
    if (b.v.kind == "soju") { n.sasl_user = login; n.sasl_password = b.v.password; }
    else n.password = login + ":" + b.v.password;
    return n;
}

/// Connect on the networks page: add new networks on soju first (a probe),
/// then make the entries and connect them (`connect` gets their indices).
/// Returns false while the bouncer is still adding.
inline bool apply_networks(Model& m, std::vector<std::size_t>& connect) {
    BouncerSetup& b = m.tools.bnc;
    ui::StayOnline& v = b.v;
    const auto a = parse_address(v.host);
    if (!a) return true;
    // new networks for soju: added before their entries can log in
    std::vector<std::string> todo;
    if (v.kind == "soju" && !b.done) {
        for (const ui::BncNet& n : v.nets)
            if (n.chosen && !n.on_bouncer)
                todo.push_back(std::format("BOUNCER ADDNETWORK name={};host={};port=6697;tls=1", attr_escape(n.name), attr_escape(n.host)));
        if (const auto other = parse_address(v.other_host)) {
            const std::string name = v.other_name.empty() ? other->host : v.other_name;
            todo.push_back(std::format("BOUNCER ADDNETWORK name={};host={};port={};tls={}", attr_escape(name), attr_escape(other->host),
                                       other->port, other->tls ? 1 : 0));
        }
    }
    if (!todo.empty() && b.goal != Goal::add) {
        b.todo = std::move(todo);
        b.v.busy = true;
        start(m, Goal::add, *a);
        return false;
    }
    // the entries: every chosen network (and the new \"another one\")
    std::vector<std::string> names;
    for (const ui::BncNet& n : v.nets) if (n.chosen) names.push_back(n.name);
    if (v.kind == "soju" && parse_address(v.other_host)) names.push_back(v.other_name.empty() ? parse_address(v.other_host)->host : v.other_name);
    if (names.empty()) names.emplace_back();   // the bouncer itself, no network
    for (const std::string& net : names) {
        core::NetworkConfig n = entry_for(b, *a, net);
        if (net.empty()) n.name = std::format("My bouncer ({})", a->host);
        std::size_t at = m.networks.size();
        for (std::size_t i = 0; i < m.networks.size(); ++i) {
            if (m.networks[i].name == n.name) at = i;
            // a direct entry for the same network stops connecting at startup: you'd be there twice
            const std::string direct = m.networks[i].name;
            if (m.networks[i].bouncer.empty() && !net.empty() && std::ranges::equal(direct, net, [](char x, char y) {
                    return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y)); }))
                m.networks[i].autoconnect = false;
        }
        if (at == m.networks.size()) m.networks.push_back(std::move(n));
        else m.networks[at] = std::move(n);
        connect.push_back(at);
    }
    v.busy = false;
    b.done = false;
    return true;
}

}  // namespace ircpp::app::bnc
