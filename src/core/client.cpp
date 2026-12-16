// src/core/client.cpp — the IRC client state machine (see client.hpp)

#include <ircpp/core/client.hpp>

#include <ircpp/irc/ctcp.hpp>
#include <ircpp/irc/numeric.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <ctime>
#include <format>
#include <ranges>
#include <utility>

namespace ircpp::core {

namespace {

// ── small tools ─────────────────────────────────────────────────────────

/// FNV-1a, so commands can be switched on: `case "join"_cmd:`
[[nodiscard]] constexpr std::uint32_t fnv1a(std::string_view s) noexcept {
    std::uint32_t h = 2166136261u;
    for (const char c : s) h = (h ^ static_cast<unsigned char>(c)) * 16777619u;
    return h;
}
constexpr std::uint32_t operator""_cmd(const char* s, std::size_t n) noexcept { return fnv1a({s, n}); }

[[nodiscard]] std::string lower_ascii(std::string_view s) {
    std::string out{s};
    for (char& c : out) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return out;
}

/// first word, and the rest
[[nodiscard]] std::pair<std::string_view, std::string_view> word(std::string_view s) noexcept {
    while (!s.empty() && s.front() == ' ') s.remove_prefix(1);
    const auto sp = s.find(' ');
    if (sp == std::string_view::npos) return {s, {}};
    std::string_view rest = s.substr(sp + 1);
    while (!rest.empty() && rest.front() == ' ') rest.remove_prefix(1);
    return {s.substr(0, sp), rest};
}

[[nodiscard]] std::string join_params(const irc::Message& m, std::size_t from) {
    std::string out;
    for (std::size_t i = from; i < m.params.size(); ++i) {
        if (!out.empty()) out += ' ';
        out += m.params[i];
    }
    return out;
}

[[nodiscard]] std::string base64(std::string_view in) {
    static constexpr char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((in.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < in.size(); i += 3) {
        const std::uint32_t n = (static_cast<std::uint32_t>(static_cast<unsigned char>(in[i])) << 16)
                              | (i + 1 < in.size() ? static_cast<std::uint32_t>(static_cast<unsigned char>(in[i + 1])) << 8 : 0u)
                              | (i + 2 < in.size() ? static_cast<std::uint32_t>(static_cast<unsigned char>(in[i + 2])) : 0u);
        out += tbl[(n >> 18) & 63];
        out += tbl[(n >> 12) & 63];
        out += i + 1 < in.size() ? tbl[(n >> 6) & 63] : '=';
        out += i + 2 < in.size() ? tbl[n & 63] : '=';
    }
    return out;
}

[[nodiscard]] std::string when(Time t) {
    const std::time_t tt = Clock::to_time_t(t);
    std::tm tm{};
    localtime_r(&tt, &tm);
    char buf[64];
    std::strftime(buf, sizeof buf, "%a %d %b %Y %H:%M:%S", &tm);
    return buf;
}

[[nodiscard]] Time from_unix(std::string_view s) {
    long long v = 0;
    for (const char c : s) {
        if (c < '0' || c > '9') break;
        v = v * 10 + (c - '0');
    }
    return Time{std::chrono::seconds{v}};
}

/// The capabilities ircpp asks for when a server offers them.
constexpr std::array wanted_caps{
    std::string_view{"multi-prefix"}, std::string_view{"away-notify"}, std::string_view{"account-notify"},
    std::string_view{"extended-join"}, std::string_view{"server-time"}, std::string_view{"chghost"},
    std::string_view{"message-tags"}, std::string_view{"userhost-in-names"}, std::string_view{"invite-notify"},
    std::string_view{"cap-notify"},
};

inline constexpr std::string_view version_reply = "ircpp 0.1 - https://github.com/1ay1/ircpp";

}  // namespace

// ── public helpers ──────────────────────────────────────────────────────

std::vector<std::string> split_message(std::string_view text, std::size_t max_bytes) {
    std::vector<std::string> out;
    max_bytes = std::max<std::size_t>(max_bytes, 8);
    while (text.size() > max_bytes) {
        std::size_t cut = max_bytes;
        while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) --cut;   // not inside a character
        if (const auto sp = text.rfind(' ', cut); sp != std::string_view::npos && sp > max_bytes / 2) cut = sp;
        out.emplace_back(text.substr(0, cut));
        text.remove_prefix(cut);
        if (!text.empty() && text.front() == ' ') text.remove_prefix(1);
    }
    if (!text.empty() || out.empty()) out.emplace_back(text);
    return out;
}

std::optional<Time> parse_server_time(std::string_view s) {
    // YYYY-MM-DDThh:mm:ss[.sss]Z
    if (s.size() < 20 || s[4] != '-' || s[7] != '-' || s[10] != 'T' || s[13] != ':' || s[16] != ':') return std::nullopt;
    const auto num = [&](std::size_t at, std::size_t n) {
        int v = 0;
        for (std::size_t i = at; i < at + n; ++i) {
            if (s[i] < '0' || s[i] > '9') return -1;
            v = v * 10 + (s[i] - '0');
        }
        return v;
    };
    const int y = num(0, 4), mo = num(5, 2), d = num(8, 2), h = num(11, 2), mi = num(14, 2), se = num(17, 2);
    if (y < 0 || mo < 1 || d < 1 || h < 0 || mi < 0 || se < 0) return std::nullopt;
    using namespace std::chrono;
    const year_month_day ymd{year{y}, month{static_cast<unsigned>(mo)}, day{static_cast<unsigned>(d)}};
    if (!ymd.ok()) return std::nullopt;
    Time t = sys_days{ymd} + hours{h} + minutes{mi} + seconds{se};
    if (s.size() > 20 && s[19] == '.') {
        int ms = 0, digits = 0;
        for (std::size_t i = 20; i < s.size() && s[i] >= '0' && s[i] <= '9' && digits < 3; ++i, ++digits) ms = ms * 10 + (s[i] - '0');
        while (digits++ < 3) ms *= 10;
        t += milliseconds{ms};
    }
    return t;
}

// ── one incoming message ────────────────────────────────────────────────

struct Client::In {
    Server&             srv;
    const irc::Message& m;
    Time                at;
    Effects&            out;

    [[nodiscard]] bool from_me() const noexcept { return srv.isupport.casemap.equal(m.source.nick, srv.nick); }
    [[nodiscard]] bool is_me(std::string_view nick) const noexcept { return srv.isupport.casemap.equal(nick, srv.nick); }
};

void Client::send(In& in, std::string line) { in.out.push_back(fx::Send{in.srv.id, std::move(line)}); }

// ── construction and lookup ─────────────────────────────────────────────

Client::Client() : formats_(default_text_events()) {}

ServerId Client::add_network(NetworkConfig cfg) {
    const ServerId id{next_server_++};
    Server s;
    s.id = id;
    s.nick = cfg.nick;
    s.cfg = std::move(cfg);
    servers_.push_back(std::move(s));
    Server& srv = servers_.back();
    Session& tab = open(srv, Kind::server, srv.cfg.name);
    servers_.back().tab = tab.id;
    if (focused_ == SessionId{}) focused_ = tab.id;
    ++rev_;
    return id;
}

const Session* Client::session(SessionId id) const noexcept {
    const auto it = std::ranges::find(sessions_, id, &Session::id);
    return it == sessions_.end() ? nullptr : &*it;
}
Session* Client::session_mut(SessionId id) noexcept {
    const auto it = std::ranges::find(sessions_, id, &Session::id);
    return it == sessions_.end() ? nullptr : &*it;
}
const Server* Client::server(ServerId id) const noexcept {
    const auto it = std::ranges::find(servers_, id, &Server::id);
    return it == servers_.end() ? nullptr : &*it;
}
Server* Client::server(ServerId id) noexcept {
    const auto it = std::ranges::find(servers_, id, &Server::id);
    return it == servers_.end() ? nullptr : &*it;
}
const Session* Client::find(ServerId srv, std::string_view name) const noexcept {
    return const_cast<Client*>(this)->find_mut(srv, name);
}
Session* Client::find_mut(ServerId srv, std::string_view name) noexcept {
    const Server* s = server(srv);
    if (s == nullptr) return nullptr;
    for (Session& x : sessions_)
        if (x.server == srv && x.kind != Kind::server && s->isupport.casemap.equal(x.name, name)) return &x;
    return nullptr;
}

Session& Client::open(Server& srv, Kind kind, std::string_view name) {
    if (kind != Kind::server)
        if (Session* s = find_mut(srv.id, name)) return *s;
    Session s;
    s.id = SessionId{next_session_++};
    s.server = srv.id;
    s.kind = kind;
    s.name = name;
    // keep a server's sessions together, the server tab first
    auto at = sessions_.end();
    if (kind != Kind::server) {
        at = std::ranges::find_if(sessions_, [&](const Session& x) { return x.server == srv.id; });
        while (at != sessions_.end() && at->server == srv.id) ++at;
    }
    ++rev_;
    return *sessions_.insert(at, std::move(s));
}

Session& Client::server_tab(Server& srv) {
    if (Session* s = session_mut(srv.tab)) return *s;
    Session& s = open(srv, Kind::server, srv.cfg.name);
    srv.tab = s.id;
    return s;
}

Session& Client::front(Server& srv) {
    if (Session* s = session_mut(focused_); s != nullptr && s->server == srv.id) return *s;
    return server_tab(srv);
}

void Client::touch(Session& s) noexcept {
    ++s.rev;
    ++rev_;
}

// ── printing ────────────────────────────────────────────────────────────

void Client::print(Session& s, Ev ev, std::vector<std::string> args, Time at, Activity act, bool hilight) {
    const EventFormat& f = formats_[static_cast<std::size_t>(ev)];
    if (f.format.empty()) return;   // an emptied format silences the event
    s.lines.push_back({at, ev, format_event(f.format, args), hilight});
    if (s.lines.size() > scrollback) {
        const std::size_t drop = s.lines.size() - scrollback;
        s.lines.erase(s.lines.begin(), s.lines.begin() + static_cast<std::ptrdiff_t>(drop));
        s.first_line += drop;
    }
    if (s.id != focused_) {
        s.activity = std::max(s.activity, act);
        if (act >= Activity::message) ++s.unread;
        if (hilight) ++s.mentions;
    }
    touch(s);
}

void Client::print_server(Server& srv, std::string_view text, Time at) {
    print(server_tab(srv), Ev::server_text, {std::string{text}}, at);
}

bool Client::mentions(const Server& srv, std::string_view text) const {
    const auto word_at = [&](std::string_view w) {
        if (w.empty()) return false;
        const std::string hay = srv.isupport.casemap.lower(text), needle = srv.isupport.casemap.lower(w);
        const auto edge = [](char c) { return !(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '[' || c == ']' || c == '\\' || c == '`' || c == '^' || c == '{' || c == '}' || c == '|'); };
        for (std::size_t p = hay.find(needle); p != std::string::npos; p = hay.find(needle, p + 1)) {
            const bool l = p == 0 || edge(hay[p - 1]);
            const bool r = p + needle.size() == hay.size() || edge(hay[p + needle.size()]);
            if (l && r) return true;
        }
        return false;
    };
    return word_at(srv.nick) || std::ranges::any_of(highlight_words, word_at);
}

// ── members ─────────────────────────────────────────────────────────────

void Client::sort_members(const Server& srv, Session& s) const {
    const auto rank = [&](const Member& m) {
        return m.prefixes.empty() ? srv.isupport.prefix_symbols.size()
                                  : srv.isupport.rank_of_symbol(m.prefixes.front()).value_or(srv.isupport.prefix_symbols.size());
    };
    std::ranges::stable_sort(s.members, [&](const Member& a, const Member& b) {
        const auto ra = rank(a), rb = rank(b);
        if (ra != rb) return ra < rb;
        return srv.isupport.casemap.less(a.nick, b.nick);
    });
    ++s.members_rev;
}

Member* Client::member(Session& s, std::string_view nick, const Server& srv) noexcept {
    const auto it = std::ranges::find_if(s.members, [&](const Member& m) { return srv.isupport.casemap.equal(m.nick, nick); });
    return it == s.members.end() ? nullptr : &*it;
}

// ── networks ────────────────────────────────────────────────────────────

Effects Client::connect(ServerId id, Time now) {
    Server* srv = server(id);
    if (srv == nullptr) return {};
    Effects out;
    if (srv->state != LinkState::offline) out.push_back(fx::Disconnect{id});
    srv->state = LinkState::connecting;
    srv->nick = srv->cfg.nick;
    srv->caps.clear();
    srv->offered_caps.clear();
    srv->isupport = {};
    ++srv->generation;
    print(server_tab(*srv), Ev::connecting, {srv->cfg.host, srv->cfg.tls ? "TLS" : "plain text", std::to_string(srv->cfg.port)}, now);
    out.push_back(fx::Connect{id, srv->cfg.host, srv->cfg.port, srv->cfg.tls, srv->cfg.verify_tls, srv->generation});
    return out;
}

Effects Client::disconnect(ServerId id, std::string_view reason, Time now) {
    Server* srv = server(id);
    if (srv == nullptr || srv->state == LinkState::offline) return {};
    Effects out;
    if (srv->state != LinkState::connecting)
        out.push_back(fx::Send{id, "QUIT :" + std::string{reason.empty() ? std::string_view{srv->cfg.quit_message} : reason}});
    out.push_back(fx::Disconnect{id});
    for (auto e : on_close(id, "you disconnected", now)) out.push_back(std::move(e));
    return out;
}

Effects Client::on_open(ServerId id, Time now) {
    Server* srv = server(id);
    if (srv == nullptr) return {};
    srv->state = LinkState::registering;
    srv->nick_tries = 0;
    print(server_tab(*srv), Ev::connected, {}, now);
    Effects out;
    out.push_back(fx::Send{id, "CAP LS 302"});
    if (!srv->cfg.password.empty()) out.push_back(fx::Send{id, "PASS " + srv->cfg.password});
    out.push_back(fx::Send{id, "NICK " + srv->nick});
    out.push_back(fx::Send{id, std::format("USER {} 0 * :{}", srv->cfg.user, srv->cfg.realname)});
    return out;
}

Effects Client::on_close(ServerId id, std::string_view reason, Time now) {
    Server* srv = server(id);
    if (srv == nullptr || srv->state == LinkState::offline) return {};
    srv->state = LinkState::offline;
    srv->ping_sent.reset();
    for (Session& s : sessions_) {
        if (s.server != id) continue;
        if (s.kind == Kind::channel) {
            s.joined = false;
            s.members.clear();
            ++s.members_rev;
        }
        print(s, Ev::disconnected, {std::string{reason}}, now);
    }
    return {};
}

void Client::focus(SessionId id) {
    if (Session* old = session_mut(focused_)) old->marker = old->line_count();
    focused_ = id;
    if (Session* s = session_mut(id)) {
        s->activity = Activity::none;
        s->unread = 0;
        s->mentions = 0;
        touch(*s);
    }
    ++rev_;
}

void Client::clear(SessionId id) {
    if (Session* s = session_mut(id)) {
        s->first_line += s->lines.size();
        s->lines.clear();
        s->marker.reset();
        touch(*s);
    }
}

Effects Client::close(SessionId id, Time now) {
    Session* s = session_mut(id);
    if (s == nullptr) return {};
    Effects out;
    Server* srv = server(s->server);
    const ServerId owner = s->server;
    if (s->kind == Kind::server) {
        if (srv != nullptr) out = disconnect(srv->id, {}, now);
        std::erase_if(sessions_, [&](const Session& x) { return x.server == owner; });
        std::erase_if(servers_, [&](const Server& x) { return x.id == owner; });
    } else {
        if (s->kind == Kind::channel && s->joined && srv != nullptr && srv->online())
            out.push_back(fx::Send{srv->id, "PART " + s->name});
        std::erase_if(sessions_, [&](const Session& x) { return x.id == id; });
    }
    if (focused_ == id || session(focused_) == nullptr) {
        focused_ = sessions_.empty() ? SessionId{} : sessions_.front().id;
        out.push_back(fx::Focus{focused_});
    }
    ++rev_;
    return out;
}

Effects Client::tick(Time now) {
    Effects out;
    for (Server& srv : servers_) {
        if (!srv.online()) continue;
        if (srv.ping_sent && now - *srv.ping_sent > lag_interval * 4) {
            // no answer to four probes' worth of time: the link is dead
            out.push_back(fx::Disconnect{srv.id});
            for (auto e : on_close(srv.id, "ping timeout", now)) out.push_back(std::move(e));
            continue;
        }
        if (!srv.ping_sent && (srv.lag.count() >= 0)) {
            srv.ping_sent = now;
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
            out.push_back(fx::Send{srv.id, std::format("PING :LAG{}", ms)});
        }
    }
    return out;
}

// ── the socket: one line ────────────────────────────────────────────────

Effects Client::on_line(ServerId id, std::string_view raw, Time now) {
    Server* srv = server(id);
    if (srv == nullptr) return {};
    const auto parsed = irc::parse(raw);
    if (!parsed) return {};
    const irc::Message& m = *parsed;
    Time at = now;
    if (const auto t = m.tag("time"))
        if (const auto st = parse_server_time(*t)) at = *st;

    Effects out;
    In in{*srv, m, at, out};
    if (const auto n = m.numeric()) {
        on_numeric(in, *n);
        return out;
    }
    static constexpr std::array<std::pair<std::string_view, Handler>, 19> handlers{{
        {"PRIVMSG", &Client::on_privmsg}, {"NOTICE", &Client::on_notice},   {"JOIN", &Client::on_join},
        {"PART", &Client::on_part},       {"QUIT", &Client::on_quit},       {"KICK", &Client::on_kick},
        {"NICK", &Client::on_nick},       {"TOPIC", &Client::on_topic},     {"MODE", &Client::on_mode},
        {"PING", &Client::on_ping},       {"PONG", &Client::on_pong},       {"CAP", &Client::on_cap},
        {"AUTHENTICATE", &Client::on_authenticate}, {"AWAY", &Client::on_away}, {"ACCOUNT", &Client::on_account},
        {"CHGHOST", &Client::on_chghost}, {"INVITE", &Client::on_invite},   {"ERROR", &Client::on_error},
        {"WALLOPS", &Client::on_notice},
    }};
    if (const auto h = std::ranges::find(handlers, std::string_view{m.command}, &std::pair<std::string_view, Handler>::first);
        h != handlers.end())
        (this->*(h->second))(in);
    else
        print_server(*srv, std::format("{} {}", m.command, join_params(m, 0)), at);
    return out;
}

// ── registration ────────────────────────────────────────────────────────

void Client::on_cap(In& in) {
    const std::string_view sub = in.m.param(1);
    if (sub == "LS" || sub == "NEW") {
        const bool more = in.m.params.size() > 3 && in.m.param(2) == "*";
        for (auto c : std::views::split(in.m.trailing(), ' ')) {
            std::string_view cap{c.begin(), c.end()};
            if (cap.empty()) continue;
            in.srv.offered_caps.emplace_back(cap.substr(0, cap.find('=')));
        }
        if (more) return;
        std::string req;
        for (const std::string& c : in.srv.offered_caps) {
            const bool sasl = c == "sasl" && !in.srv.cfg.sasl_user.empty() && in.srv.state == LinkState::registering;
            if (std::ranges::contains(wanted_caps, std::string_view{c}) || sasl) {
                if (in.srv.has_cap(c)) continue;
                if (!req.empty()) req += ' ';
                req += c;
            }
        }
        in.srv.offered_caps.clear();
        if (!req.empty()) send(in, "CAP REQ :" + req);
        else if (sub == "LS") send(in, "CAP END");
    } else if (sub == "ACK") {
        bool sasl = false;
        for (auto c : std::views::split(in.m.trailing(), ' ')) {
            std::string_view cap{c.begin(), c.end()};
            if (cap.empty()) continue;
            if (cap.front() == '-') { std::erase(in.srv.caps, std::string{cap.substr(1)}); continue; }
            in.srv.caps.emplace_back(cap);
            sasl = sasl || cap == "sasl";
        }
        print(server_tab(in.srv), Ev::cap_list, {in.srv.name, std::string{in.m.trailing()}}, in.at);
        if (in.srv.state != LinkState::registering) return;
        if (sasl) send(in, "AUTHENTICATE PLAIN");
        else send(in, "CAP END");
    } else if (sub == "NAK") {
        if (in.srv.state == LinkState::registering) send(in, "CAP END");
    } else if (sub == "DEL") {
        for (auto c : std::views::split(in.m.trailing(), ' ')) std::erase(in.srv.caps, std::string{std::string_view{c.begin(), c.end()}});
    }
}

void Client::on_authenticate(In& in) {
    if (in.m.param(0) != "+") return;
    const auto& c = in.srv.cfg;
    std::string blob = c.sasl_user;
    ((blob += '\0') += c.sasl_user) += '\0';
    blob += c.sasl_password;
    send(in, "AUTHENTICATE " + base64(blob));
}

void Client::registered(In& in) {
    Server& srv = in.srv;
    srv.state = LinkState::online;
    srv.nick = in.m.param(0);
    srv.name = in.m.source.nick;
    srv.ping_sent.reset();
    print_server(srv, in.m.trailing(), in.at);
    for (const std::string& cmd : srv.cfg.commands)
        for (auto e : input(srv.tab, cmd.starts_with('/') ? cmd : "/" + cmd, in.at)) in.out.push_back(std::move(e));
    // autojoin: channels with keys first, as JOIN wants them paired
    std::vector<std::pair<std::string, std::string>> chans;
    for (const std::string& a : srv.cfg.autojoin) {
        const auto [name, key] = word(a);
        if (!name.empty()) chans.emplace_back(name, key);
    }
    // rejoin what was open before a reconnect
    for (const Session& s : sessions_)
        if (s.server == srv.id && s.kind == Kind::channel &&
            std::ranges::none_of(chans, [&](const auto& c) { return srv.isupport.casemap.equal(c.first, s.name); }))
            chans.emplace_back(s.name, std::string{});
    std::ranges::stable_partition(chans, [](const auto& c) { return !c.second.empty(); });
    if (!chans.empty()) {
        std::string names, keys;
        for (const auto& [n, k] : chans) {
            if (!names.empty()) names += ',';
            names += n;
            if (!k.empty()) { if (!keys.empty()) keys += ','; keys += k; }
        }
        send(in, "JOIN " + names + (keys.empty() ? "" : " " + keys));
    }
}

void Client::on_ping(In& in) { send(in, "PONG :" + std::string{in.m.trailing()}); }

void Client::on_pong(In& in) {
    const std::string_view tok = in.m.trailing();
    if (!tok.starts_with("LAG") || !in.srv.ping_sent) return;
    in.srv.lag = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - *in.srv.ping_sent);
    in.srv.ping_sent.reset();
    ++rev_;
}

// ── messages ────────────────────────────────────────────────────────────

void Client::on_privmsg(In& in) {
    Server& srv = in.srv;
    std::string_view target = in.m.param(0);
    const std::string_view text = in.m.trailing();
    const std::string& nick = in.m.source.nick;
    // STATUSMSG: "@#chan" reaches the channel's ops
    while (!target.empty() && srv.isupport.prefix_symbols.find(target.front()) != std::string::npos &&
           target.size() > 1 && srv.isupport.is_channel(target.substr(1)))
        target.remove_prefix(1);
    const bool to_channel = srv.isupport.is_channel(target);

    if (const auto ctcp = irc::parse_ctcp(text)) {
        if (ctcp->command == "ACTION") {
            if (to_channel) {
                Session& s = open(srv, Kind::channel, target);
                const bool hl = !in.from_me() && mentions(srv, ctcp->args);
                const Member* mb = member(s, nick, srv);
                print(s, in.from_me() ? Ev::your_action : hl ? Ev::chan_action_hilight : Ev::chan_action,
                      {in.from_me() || hl ? nick : shown_nick(nick), ctcp->args, mb && mb->top() ? std::string(1, mb->top()) : ""}, in.at,
                      hl ? Activity::highlight : Activity::message, hl);
                if (hl) in.out.push_back(fx::Notify{std::format("{} on {}", nick, target), "* " + nick + " " + ctcp->args});
            } else {
                Session& q = open(srv, Kind::query, in.from_me() ? target : std::string_view{nick});
                print(q, in.from_me() ? Ev::your_action : Ev::private_action, {in.from_me() ? nick : shown_nick(nick), ctcp->args},
                      in.at, Activity::highlight, !in.from_me());
            }
            return;
        }
        if (in.from_me()) return;
        // answer the well-known requests, quietly report the rest
        if (ctcp->command == "VERSION") send(in, std::format("NOTICE {} :{}", nick, irc::make_ctcp("VERSION", version_reply)));
        else if (ctcp->command == "PING") send(in, std::format("NOTICE {} :{}", nick, irc::make_ctcp("PING", ctcp->args)));
        else if (ctcp->command == "TIME") send(in, std::format("NOTICE {} :{}", nick, irc::make_ctcp("TIME", when(Clock::now()))));
        else if (ctcp->command == "CLIENTINFO") send(in, std::format("NOTICE {} :{}", nick, irc::make_ctcp("CLIENTINFO", "ACTION CLIENTINFO PING TIME VERSION")));
        print(front(srv), Ev::ctcp_generic, {ctcp->command, nick}, in.at);
        return;
    }

    if (to_channel) {
        Session& s = open(srv, Kind::channel, target);
        const bool me = in.from_me();
        const bool hl = !me && mentions(srv, text);
        const Member* mb = member(s, nick, srv);
        const std::string mode = mb && mb->top() ? std::string(1, mb->top()) : "";
        print(s, me ? Ev::your_message : hl ? Ev::chan_msg_hilight : Ev::chan_message,
              {me || hl ? nick : shown_nick(nick), std::string{text}, mode},
              in.at, hl ? Activity::highlight : Activity::message, hl);
        if (hl) in.out.push_back(fx::Notify{std::format("{} on {}", nick, target), std::string{text}});
    } else if (in.from_me()) {
        Session& q = open(srv, Kind::query, target);   // a message we sent from elsewhere
        print(q, Ev::your_message, {nick, std::string{text}, ""}, in.at);
    } else {
        Session& q = open(srv, Kind::query, nick);
        print(q, Ev::private_message, {shown_nick(nick), std::string{text}}, in.at, Activity::highlight, true);
        in.out.push_back(fx::Notify{nick, std::string{text}});
    }
}

void Client::on_notice(In& in) {
    Server& srv = in.srv;
    const std::string_view target = in.m.param(0);
    const std::string_view text = in.m.trailing();
    const std::string& from = in.m.source.nick;
    if (in.m.command == "WALLOPS") { print(server_tab(srv), Ev::notice, {from + "/wallops", std::string{text}}, in.at); return; }
    if (from.empty() || in.m.source.is_server() || srv.state != LinkState::online) {
        print(server_tab(srv), Ev::server_text, {std::string{text}}, in.at);
        return;
    }
    if (const auto ctcp = irc::parse_ctcp(text)) {
        print(front(srv), Ev::generic, {"\x03" "26--\x0f", std::format("CTCP {} reply from {}: {}", ctcp->command, from, ctcp->args)}, in.at);
        return;
    }
    if (srv.isupport.is_channel(target)) {
        if (Session* s = find_mut(srv.id, target)) print(*s, Ev::chan_notice, {from, std::string{target}, std::string{text}}, in.at, Activity::message);
        return;
    }
    // a private notice: where you are looking (or its query, if one is open)
    Session* q = find_mut(srv.id, from);
    print(q ? *q : front(srv), Ev::notice, {from, std::string{text}}, in.at, Activity::message);
}

void Client::on_join(In& in) {
    Server& srv = in.srv;
    const std::string chan{in.m.param(0)};
    const std::string& nick = in.m.source.nick;
    if (in.from_me()) {
        Session& s = open(srv, Kind::channel, chan);
        s.joined = true;
        s.members.clear();
        s.names_open = false;
        ++s.members_rev;
        print(s, Ev::you_joined, {nick, chan, in.m.source.userhost()}, in.at, Activity::none);
        in.out.push_back(fx::Focus{s.id});
        return;
    }
    Session* s = find_mut(srv.id, chan);
    if (s == nullptr) return;
    if (member(*s, nick, srv) == nullptr) {
        Member mb{.nick = nick, .user = in.m.source.user, .host = in.m.source.host};
        if (in.m.params.size() >= 3) {   // extended-join: account and real name
            if (in.m.param(1) != "*") mb.account = in.m.param(1);
            mb.realname = in.m.param(2);
        }
        s->members.push_back(std::move(mb));
        sort_members(srv, *s);
    }
    print(*s, Ev::join, {nick, chan, in.m.source.userhost(), std::string{in.m.param(1)}}, in.at);
}

void Client::on_part(In& in) {
    Server& srv = in.srv;
    const std::string chan{in.m.param(0)};
    Session* s = find_mut(srv.id, chan);
    if (s == nullptr) return;
    const std::string reason = in.m.params.size() > 1 ? std::string{in.m.param(1)} : std::string{};
    if (in.from_me()) {
        s->joined = false;
        s->members.clear();
        ++s->members_rev;
        print(*s, Ev::you_parted, {in.m.source.nick, in.m.source.userhost(), chan}, in.at);
        return;
    }
    std::erase_if(s->members, [&](const Member& m) { return srv.isupport.casemap.equal(m.nick, in.m.source.nick); });
    ++s->members_rev;
    if (reason.empty()) print(*s, Ev::part, {in.m.source.nick, in.m.source.userhost(), chan}, in.at);
    else print(*s, Ev::part_reason, {in.m.source.nick, in.m.source.userhost(), chan, reason}, in.at);
}

void Client::on_quit(In& in) {
    Server& srv = in.srv;
    const std::string& nick = in.m.source.nick;
    const std::string reason{in.m.trailing()};
    for (Session& s : sessions_) {
        if (s.server != srv.id) continue;
        const bool was_here = std::erase_if(s.members, [&](const Member& m) { return srv.isupport.casemap.equal(m.nick, nick); }) > 0;
        if (was_here) ++s.members_rev;
        if (was_here || (s.kind == Kind::query && srv.isupport.casemap.equal(s.name, nick)))
            print(s, Ev::quit, {nick, reason, in.m.source.userhost()}, in.at);
    }
}

void Client::on_kick(In& in) {
    Server& srv = in.srv;
    const std::string chan{in.m.param(0)}, victim{in.m.param(1)};
    const std::string reason = in.m.params.size() > 2 ? std::string{in.m.param(2)} : std::string{};
    Session* s = find_mut(srv.id, chan);
    if (s == nullptr) return;
    if (in.is_me(victim)) {
        s->joined = false;
        s->members.clear();
        ++s->members_rev;
        print(*s, Ev::you_kicked, {victim, victim, chan, in.m.source.nick, reason}, in.at, Activity::highlight, true);
        return;
    }
    std::erase_if(s->members, [&](const Member& m) { return srv.isupport.casemap.equal(m.nick, victim); });
    ++s->members_rev;
    print(*s, Ev::kick, {in.m.source.nick, victim, chan, reason}, in.at);
}

void Client::on_nick(In& in) {
    Server& srv = in.srv;
    const std::string old = in.m.source.nick, now{in.m.param(0)};
    const bool me = in.from_me();
    if (me) {
        srv.nick = now;
        print(server_tab(srv), Ev::your_nick_change, {old, now}, in.at);
    }
    for (Session& s : sessions_) {
        if (s.server != srv.id) continue;
        if (Member* m = member(s, old, srv)) {
            m->nick = now;
            sort_members(srv, s);
            print(s, me ? Ev::your_nick_change : Ev::change_nick, {old, now}, in.at);
        } else if (s.kind == Kind::query && srv.isupport.casemap.equal(s.name, old)) {
            s.name = now;
            print(s, Ev::change_nick, {old, now}, in.at);
        }
    }
}

void Client::on_topic(In& in) {
    Session* s = find_mut(in.srv.id, in.m.param(0));
    if (s == nullptr) return;
    s->topic = in.m.trailing();
    s->topic_by = in.m.source.nick;
    s->topic_at = in.at;
    print(*s, Ev::topic_change, {in.m.source.nick, s->topic, s->name}, in.at);
}

void Client::on_mode(In& in) {
    Server& srv = in.srv;
    const std::string_view target = in.m.param(0);
    const std::string desc = join_params(in.m, 1);
    if (!srv.isupport.is_channel(target)) {
        print(server_tab(srv), Ev::raw_modes, {in.m.source.nick, desc}, in.at);
        return;
    }
    Session* s = find_mut(srv.id, target);
    if (s == nullptr) return;
    const auto args = std::span{in.m.params}.subspan(std::min<std::size_t>(2, in.m.params.size()));
    bool members_changed = false;
    for (const irc::ModeChange& c : irc::parse_modes(srv.isupport, in.m.param(1), args)) {
        switch (srv.isupport.kind_of(c.mode)) {
            case irc::ModeKind::prefix: {
                Member* m = member(*s, c.arg, srv);
                const auto sym = srv.isupport.symbol_for_mode(c.mode);
                if (m == nullptr || !sym) break;
                std::erase(m->prefixes, *sym);
                if (c.adding) {
                    // keep the symbols ordered by rank
                    m->prefixes += *sym;
                    std::ranges::sort(m->prefixes, {}, [&](char x) { return srv.isupport.rank_of_symbol(x).value_or(99); });
                }
                members_changed = true;
                break;
            }
            case irc::ModeKind::flag:
            case irc::ModeKind::set_arg:
            case irc::ModeKind::always_arg: {
                std::string flags = s->modes.empty() ? std::string{"+"} : s->modes.substr(0, s->modes.find(' '));
                std::erase(flags, c.mode);
                if (c.adding) flags += c.mode;
                s->modes = flags;
                break;
            }
            case irc::ModeKind::list: break;
        }
    }
    if (members_changed) sort_members(srv, *s);
    print(*s, Ev::chan_mode, {in.m.source.nick, desc, s->name}, in.at);
}

void Client::on_away(In& in) {
    for (Session& s : sessions_) {
        if (s.server != in.srv.id) continue;
        if (Member* m = member(s, in.m.source.nick, in.srv)) {
            m->away = !in.m.params.empty();
            ++s.members_rev;
            touch(s);
        }
    }
}

void Client::on_account(In& in) {
    const std::string_view acct = in.m.param(0);
    for (Session& s : sessions_)
        if (s.server == in.srv.id)
            if (Member* m = member(s, in.m.source.nick, in.srv)) m->account = acct == "*" ? "" : std::string{acct};
}

void Client::on_chghost(In& in) {
    for (Session& s : sessions_)
        if (s.server == in.srv.id)
            if (Member* m = member(s, in.m.source.nick, in.srv)) {
                m->user = in.m.param(0);
                m->host = in.m.param(1);
                ++s.members_rev;
            }
}

void Client::on_invite(In& in) {
    if (!in.is_me(in.m.param(0))) return;   // invite-notify about someone else
    print(front(in.srv), Ev::invited, {std::string{in.m.param(1)}, in.m.source.nick, in.srv.name}, in.at, Activity::highlight, true);
}

void Client::on_error(In& in) { print(server_tab(in.srv), Ev::server_error, {std::string{in.m.trailing()}}, in.at); }

// ── numerics ────────────────────────────────────────────────────────────

void Client::on_numeric(In& in, int n) {
    using irc::Reply;
    Server& srv = in.srv;
    const irc::Message& m = in.m;
    const auto rest = [&](std::size_t from) { return join_params(m, from); };

    switch (static_cast<Reply>(n)) {
        case Reply::welcome: registered(in); return;
        case Reply::isupport:
            srv.isupport.apply(m);
            print_server(srv, rest(1), in.at);
            return;
        case Reply::motd: case Reply::motdstart: case Reply::endofmotd:
            print(server_tab(srv), Ev::motd, {std::string{m.trailing()}}, in.at);
            return;
        case Reply::topic:
            if (Session* s = find_mut(srv.id, m.param(1))) {
                s->topic = m.trailing();
                print(*s, Ev::topic, {s->name, s->topic}, in.at, Activity::none);
            }
            return;
        case Reply::notopic:
            if (Session* s = find_mut(srv.id, m.param(1))) s->topic.clear();
            return;
        case Reply::topicwhotime:
            if (Session* s = find_mut(srv.id, m.param(1))) {
                s->topic_by = irc::Source::parse(m.param(2)).nick;
                s->topic_at = from_unix(m.param(3));
                print(*s, Ev::topic_creation, {s->name, s->topic_by, when(s->topic_at)}, in.at, Activity::none);
            }
            return;
        case Reply::namreply: {
            Session* s = find_mut(srv.id, m.param(2));
            if (s == nullptr || (!s->names_open && !s->members.empty() && !s->joined)) {
                print(front(srv), Ev::server_text, {std::format("{}: {}", m.param(2), m.trailing())}, in.at);
                return;
            }
            if (!s->names_open) { s->members.clear(); s->names_open = true; }
            for (auto e : std::views::split(m.trailing(), ' ')) {
                const std::string_view entry{e.begin(), e.end()};
                if (entry.empty()) continue;
                const auto [syms, who] = srv.isupport.split_prefixes(entry);
                const irc::Source src = irc::Source::parse(who);
                s->members.push_back(Member{.nick = src.nick, .prefixes = std::string{syms}, .user = src.user, .host = src.host});
            }
            return;
        }
        case Reply::endofnames:
            if (Session* s = find_mut(srv.id, m.param(1))) {
                s->names_open = false;
                sort_members(srv, *s);
                touch(*s);
                if (s->joined && s->members.size() <= 500) {
                    srv.who_pending.emplace_back(s->name);
                    send(in, "WHO " + s->name);
                }
            }
            return;
        case Reply::whoreply: {
            // me chan user host server nick flags :hops realname
            const std::string_view chan = m.param(1);
            const bool silent = std::ranges::any_of(srv.who_pending, [&](const std::string& c) { return srv.isupport.casemap.equal(c, chan); });
            if (Session* s = find_mut(srv.id, chan))
                if (Member* mb = member(*s, m.param(5), srv)) {
                    mb->user = m.param(2);
                    mb->host = m.param(3);
                    mb->away = m.param(6).starts_with('G');
                    const auto [hops, real] = word(m.trailing());
                    mb->realname = real;
                    ++s->members_rev;
                }
            if (!silent) print(front(srv), Ev::server_text, {rest(1)}, in.at);
            return;
        }
        case Reply::endofwho: {
            const auto before = srv.who_pending.size();
            std::erase_if(srv.who_pending, [&](const std::string& c) { return srv.isupport.casemap.equal(c, m.param(1)); });
            if (before == srv.who_pending.size()) print(front(srv), Ev::server_text, {std::string{m.trailing()}}, in.at);
            ++rev_;
            return;
        }
        case Reply::channelmodeis:
            if (Session* s = find_mut(srv.id, m.param(1))) {
                s->modes = rest(2);
                touch(*s);
            }
            return;
        case Reply::creationtime:
            if (Session* s = find_mut(srv.id, m.param(1)))
                print(*s, Ev::chan_creation, {s->name, when(from_unix(m.param(2)))}, in.at, Activity::none);
            return;
        case Reply::away:
            print(front(srv), Ev::user_away, {std::string{m.param(1)}, std::string{m.trailing()}}, in.at);
            return;
        case Reply::unaway: case Reply::nowaway:
            srv.away = n == +Reply::nowaway;
            print_server(srv, m.trailing(), in.at);
            ++rev_;
            return;
        case Reply::whoisuser:
            print(front(srv), Ev::whois, {std::string{m.param(1)}, std::format("({}@{}): {}", m.param(2), m.param(3), m.trailing())}, in.at);
            return;
        case Reply::whoisserver: case Reply::whoisoperator: case Reply::whoisidle: case Reply::whoischannels:
        case Reply::whoisaccount: case Reply::whoishost: case Reply::endofwhois:
            print(front(srv), Ev::whois, {std::string{m.param(1)}, rest(2)}, in.at);
            return;
        case Reply::nicknameinuse: case Reply::erroneusnickname:
            if (srv.state == LinkState::registering) {
                const std::string next = srv.nick_tries++ == 0 && !srv.cfg.nick2.empty() ? srv.cfg.nick2 : srv.nick + "_";
                print(server_tab(srv), Ev::nick_in_use, {srv.nick, next}, in.at);
                srv.nick = next;
                send(in, "NICK " + next);
            } else {
                print(front(srv), Ev::server_error, {std::format("{}: {}", m.param(1), m.trailing())}, in.at);
            }
            return;
        case Reply::bannedfromchan:
            print(front(srv), Ev::banned, {std::string{m.param(1)}}, in.at);
            return;
        case Reply::loggedin: case Reply::loggedout:
            print_server(srv, m.trailing(), in.at);
            return;
        case Reply::saslsuccess:
            print_server(srv, m.trailing(), in.at);
            if (srv.state == LinkState::registering) send(in, "CAP END");
            return;
        case Reply::saslfail: case Reply::sasltoolong: case Reply::saslaborted: case Reply::saslalready:
            print(server_tab(srv), Ev::server_error, {std::string{m.trailing()}}, in.at);
            if (srv.state == LinkState::registering) send(in, "CAP END");
            return;
        default: break;
    }
    if (irc::is_error(n)) {
        // "<nick> <thing> :reason" -> "thing: reason"
        const std::string what = m.params.size() > 2 ? join_params(irc::Message{"", {m.params.begin() + 1, m.params.end() - 1}}, 0) : "";
        print(front(srv), Ev::server_error, {what.empty() ? std::string{m.trailing()} : std::format("{}: {}", what, m.trailing())}, in.at);
        return;
    }
    print_server(srv, rest(1), in.at);
}

// ── the input box ───────────────────────────────────────────────────────

Effects Client::input(SessionId sid, std::string_view text, Time now) {
    Session* here = session_mut(sid);
    if (here == nullptr) return {};
    Server* srvp = server(here->server);
    if (srvp == nullptr) return {};
    Server& srv = *srvp;
    Effects out;
    const auto send = [&](std::string line) { out.push_back(fx::Send{srv.id, std::move(line)}); };
    const auto note = [&](std::string_view msg) { print(*session_mut(sid), Ev::server_text, {std::string{msg}}, now, Activity::none); };
    const auto offline = [&] {
        if (srv.online() || srv.state == LinkState::registering) return false;
        note("not connected: use /server or the Network List");
        return true;
    };
    // a message to a channel or a nick; shown locally (no echo-message)
    const auto say = [&](std::string_view target, std::string_view msg) {
        if (offline()) return;
        Session* dest = find_mut(srv.id, target);
        for (const std::string& part : split_message(msg, 400)) {
            send(std::format("PRIVMSG {} :{}", target, part));
            if (dest != nullptr) {
                const Member* mb = dest->kind == Kind::channel ? member(*dest, srv.nick, srv) : nullptr;
                print(*dest, Ev::your_message, {srv.nick, part, mb && mb->top() ? std::string(1, mb->top()) : ""}, now, Activity::none);
            } else {
                print(*session_mut(sid), Ev::message_send, {std::string{target}, part}, now, Activity::none);
            }
        }
    };

    if (!text.starts_with('/') || text.starts_with("//")) {
        if (text.starts_with("//")) text.remove_prefix(1);
        if (text.empty()) return out;
        if (here->kind == Kind::server) { note("not in a channel: /join #channel, or /msg nick text"); return out; }
        say(here->name, text);
        return out;
    }

    const auto [cmd_raw, args] = word(text.substr(1));
    const std::string cmd = lower_ascii(cmd_raw);
    const auto [a1, rest1] = word(args);
    const std::string here_name = here->name;
    const bool in_channel = here->kind == Kind::channel;

    switch (fnv1a(cmd)) {
        case "join"_cmd: case "j"_cmd:
            if (a1.empty()) { note("usage: /join #channel [key]"); break; }
            if (!offline()) {
                std::string chan{a1};
                if (!srv.isupport.is_channel(chan)) chan.insert(chan.begin(), '#');
                send(rest1.empty() ? "JOIN " + chan : std::format("JOIN {} {}", chan, rest1));
            }
            break;
        case "part"_cmd: case "leave"_cmd: {
            const bool named = srv.isupport.is_channel(a1);
            const std::string chan = named ? std::string{a1} : here_name;
            const std::string_view reason = named ? rest1 : args;
            if (!named && !in_channel) { note("usage: /part [#channel] [reason]"); break; }
            if (!offline()) send(reason.empty() ? "PART " + chan : std::format("PART {} :{}", chan, reason));
            break;
        }
        case "msg"_cmd: case "m"_cmd:
            if (a1.empty() || rest1.empty()) { note("usage: /msg nick text"); break; }
            say(a1, rest1);
            break;
        case "say"_cmd:
            if (here->kind == Kind::server) { note("not in a channel"); break; }
            say(here_name, args);
            break;
        case "query"_cmd: {
            if (a1.empty()) { note("usage: /query nick [text]"); break; }
            const SessionId q = open(srv, Kind::query, a1).id;
            out.push_back(fx::Focus{q});
            if (!rest1.empty()) say(a1, rest1);
            break;
        }
        case "me"_cmd: case "action"_cmd: {
            if (here->kind == Kind::server || args.empty()) { note("usage: /me action (in a channel or a query)"); break; }
            if (offline()) break;
            send(std::format("PRIVMSG {} :{}", here_name, irc::make_ctcp("ACTION", args)));
            Session* h = session_mut(sid);
            const Member* mb = h->kind == Kind::channel ? member(*h, srv.nick, srv) : nullptr;
            print(*h, Ev::your_action, {srv.nick, std::string{args}, mb && mb->top() ? std::string(1, mb->top()) : ""}, now, Activity::none);
            break;
        }
        case "notice"_cmd:
            if (a1.empty() || rest1.empty()) { note("usage: /notice target text"); break; }
            if (offline()) break;
            send(std::format("NOTICE {} :{}", a1, rest1));
            print(*session_mut(sid), Ev::notice_send, {std::string{a1}, std::string{rest1}}, now, Activity::none);
            break;
        case "nick"_cmd:
            if (a1.empty()) { note("usage: /nick newnick"); break; }
            if (srv.state == LinkState::offline) { srv.nick = a1; srv.cfg.nick = a1; note(std::format("you will be {}", a1)); break; }
            send("NICK " + std::string{a1});
            break;
        case "topic"_cmd: {
            const bool named = srv.isupport.is_channel(a1);
            const std::string chan = named ? std::string{a1} : here_name;
            const std::string_view t = named ? rest1 : args;
            if (!named && !in_channel) { note("usage: /topic [#channel] [new topic]"); break; }
            if (offline()) break;
            send(t.empty() ? "TOPIC " + chan : std::format("TOPIC {} :{}", chan, t));
            break;
        }
        case "mode"_cmd:
            if (offline()) break;
            send(srv.isupport.is_channel(a1) || a1 == srv.nick ? "MODE " + std::string{args}
                                                                : std::format("MODE {} {}", in_channel ? here_name : srv.nick, args));
            break;
        case "op"_cmd: case "deop"_cmd: case "voice"_cmd: case "devoice"_cmd: case "hop"_cmd: case "dehop"_cmd: {
            if (!in_channel || args.empty()) { note(std::format("usage: /{} nick [nick ...] (in a channel)", cmd)); break; }
            if (offline()) break;
            const bool add = !cmd.starts_with("de");
            const char mode = cmd.ends_with("op") ? (cmd.ends_with("hop") ? 'h' : 'o') : 'v';
            std::vector<std::string> nicks;
            for (auto w : std::views::split(args, ' ')) if (!std::ranges::empty(w)) nicks.emplace_back(std::string_view{w.begin(), w.end()});
            for (std::size_t i = 0; i < nicks.size(); i += static_cast<std::size_t>(std::max(srv.isupport.modes, 1))) {
                const std::size_t n = std::min(nicks.size() - i, static_cast<std::size_t>(std::max(srv.isupport.modes, 1)));
                std::string line = std::format("MODE {} {}{}", here_name, add ? '+' : '-', std::string(n, mode));
                for (std::size_t k = i; k < i + n; ++k) (line += ' ') += nicks[k];
                send(std::move(line));
            }
            break;
        }
        case "kick"_cmd:
            if (!in_channel || a1.empty()) { note("usage: /kick nick [reason] (in a channel)"); break; }
            if (!offline()) send(std::format("KICK {} {} :{}", here_name, a1, rest1.empty() ? srv.nick : rest1));
            break;
        case "ban"_cmd:
            if (!in_channel || a1.empty()) { note("usage: /ban nick|mask (in a channel)"); break; }
            if (!offline()) {
                std::string mask{a1};
                if (mask.find_first_of("!@*") == std::string::npos) {
                    const Member* mb = member(*session_mut(sid), a1, srv);
                    mask = mb && !mb->host.empty() ? "*!*@" + mb->host : mask + "!*@*";
                }
                send(std::format("MODE {} +b {}", here_name, mask));
            }
            break;
        case "invite"_cmd:
            if (a1.empty()) { note("usage: /invite nick [#channel]"); break; }
            if (!offline()) send(std::format("INVITE {} {}", a1, rest1.empty() ? std::string_view{here_name} : rest1));
            break;
        case "whois"_cmd: case "wi"_cmd:
            if (a1.empty()) { note("usage: /whois nick"); break; }
            if (!offline()) send("WHOIS " + std::string{args});
            break;
        case "away"_cmd:
            if (!offline()) send(args.empty() ? std::string{"AWAY :away"} : "AWAY :" + std::string{args});
            break;
        case "back"_cmd:
            if (!offline()) send("AWAY");
            break;
        case "names"_cmd:
            if (!offline()) send("NAMES " + (a1.empty() ? here_name : std::string{a1}));
            break;
        case "list"_cmd:
            if (!offline()) send("LIST " + std::string{args});
            break;
        case "ctcp"_cmd:
            if (a1.empty() || rest1.empty()) { note("usage: /ctcp nick REQUEST [args]"); break; }
            if (!offline()) {
                const auto [req, req_args] = word(rest1);
                std::string upper{req};
                for (char& c : upper) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
                send(std::format("PRIVMSG {} :{}", a1, irc::make_ctcp(upper, req_args)));
                print(*session_mut(sid), Ev::ctcp_send, {std::string{a1}, upper}, now, Activity::none);
            }
            break;
        case "quote"_cmd: case "raw"_cmd:
            if (args.empty()) { note("usage: /quote RAW LINE"); break; }
            if (!offline()) send(std::string{args});
            break;
        case "quit"_cmd: case "disconnect"_cmd:
            return disconnect(srv.id, args, now);
        case "reconnect"_cmd:
            return connect(srv.id, now);
        case "server"_cmd: case "connect"_cmd: {
            if (!a1.empty()) {
                // /server host [port] [-tls|-notls]
                srv.cfg.host = a1;
                for (auto w : std::views::split(rest1, ' ')) {
                    const std::string_view s{w.begin(), w.end()};
                    if (s == "-tls" || s == "-ssl") srv.cfg.tls = true;
                    else if (s == "-notls") srv.cfg.tls = false;
                    else if (!s.empty() && s.front() >= '0' && s.front() <= '9') {
                        srv.cfg.port = static_cast<std::uint16_t>(std::stoi(std::string{s.starts_with('+') ? s.substr(1) : s}));
                    } else if (s.starts_with('+')) {
                        srv.cfg.tls = true;
                        srv.cfg.port = static_cast<std::uint16_t>(std::stoi(std::string{s.substr(1)}));
                    }
                }
                if (srv.cfg.name.empty()) srv.cfg.name = a1;
            }
            if (srv.cfg.host.empty()) { note("usage: /server host [port] [-tls|-notls]"); break; }
            return connect(srv.id, now);
        }
        case "close"_cmd:
            return close(sid, now);
        case "clear"_cmd:
            clear(sid);
            break;
        case "echo"_cmd:
            print(*session_mut(sid), Ev::generic, {"", std::string{args}}, now, Activity::none);
            break;
        case "help"_cmd:
            note("commands: /join /part /msg /query /me /notice /nick /topic /mode /op /deop /voice /devoice "
                 "/kick /ban /invite /whois /away /back /names /list /ctcp /quote /server /reconnect /quit "
                 "/close /clear /echo /help — anything else goes to the server as is");
            break;
        default:
            // unknown commands go to the server verbatim: /stats, /motd, /oper ...
            if (!offline()) {
                std::string upper{cmd_raw};
                for (char& c : upper) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
                send(args.empty() ? upper : std::format("{} {}", upper, args));
            }
            break;
    }
    return out;
}

}  // namespace ircpp::core
