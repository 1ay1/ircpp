#pragma once
// ircpp/bouncer.hpp — staying online: the setup wizard and the Bouncer window
//
//   bouncer_wizard   "Stay online - ircpp", 560 wide, not resizable: a stack
//                    of pages (choose, bouncer, networks, persist, explain),
//                    each a bold heading and a 8px-spaced column, then
//                    _Back  ............ _Cancel _Next
//   bouncer_window   "Bouncer - ircpp", 560x420: heading, subtitle, the
//                    set-up/start/stop/remove row, a notebook (Networks,
//                    Channels, Access, Storage), a note, then
//                    "Use _another bouncer..."  ....  _Close
//   bouncer_add_network  "Add a network to the bouncer", 420 wide

#include "dialog.hpp"
#include "listview.hpp"
#include "logo.hpp"

#include <array>
#include <string>
#include <vector>

namespace ircpp::ui {

/// GtkSwitch: a 46x26 pill with a round knob, the accent when on.
[[nodiscard]] inline Node switch_toggle(const Ui& u, std::string_view id, bool on, std::size_t i = no_index) {
    const Chrome& k = u.L.ui;
    const auto id64 = detail::nid(id, i);
    const bool hov = u.hovered(id64);
    Rgb track = on ? k.selected_bg : mix(k.bg, k.fg, hov ? 0.22f : 0.15f);
    Node n = (z(box() | size(46, 26) | pill | bg(track),
                box() | size(22, 22) | pill | bg(colors::white) | shadow(2, colors::black.fade(0.25f), {0, 1})
                      | absolute(on ? 22.0f : 2.0f, 2))
              | size(46, 26)).build();
    n.style().id = id64;
    n.style().cursor = CursorShape::arrow;
    return n;
}

namespace detail {
[[nodiscard]] inline Node para(const Ui& u, std::string_view s, bool dim = true) {
    return (text_owned(std::string{s}) | font(u.L.ui_size) | fg(dim ? u.L.ui.dim : u.L.ui.fg) | wrap_text).build();
}
/// a label: entry grid, column 0 left-aligned, 10px apart, rows 6px apart
[[nodiscard]] inline Node form(const Ui& u, std::vector<std::pair<std::string, Node>> rows, float label_w = 110) {
    std::vector<Node> out;
    for (auto& [l, w] : rows)
        out.push_back((h(label(u, l) | width(label_w), node(std::move(w)) | grow(1, 1)) | gap(10) | align(Align::center) | fill_width()).build());
    return (v_list(std::move(out), 6) | fill_width()).build();
}
/// rich text with <b>..</b> runs (a few labels use markup)
[[nodiscard]] inline Node marked(const Ui& u, std::string_view s, Rgb ink, float size = 0) {
    std::vector<Node> words;
    bool b = false;
    std::string w;
    const auto flush = [&] {
        if (w.empty()) return;
        Node t = Node(text_owned(w) | font(size > 0 ? size : u.L.ui_size) | fg(ink));
        if (b) { t.style().text.set |= text_bits::weight; t.style().text.weight = FontWeight::bold; }
        words.push_back(std::move(t));
        w.clear();
    };
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s.substr(i, 3) == "<b>") { flush(); b = true; i += 2; continue; }
        if (s.substr(i, 4) == "</b>") { flush(); b = false; i += 3; continue; }
        w += s[i];
        if (s[i] == ' ' || s[i] == '\n') flush();
    }
    flush();
    return (h_list(std::move(words)) | wrap | align(Align::start) | fill_width()).build();
}
}  // namespace detail

// ── the wizard ──────────────────────────────────────────────────────────

struct BouncerWizardState {
    enum Page { choose, bouncer, networks, persist, explain } page = choose;
    std::vector<std::string> detected;              ///< bouncers found on this computer; empty: still looking
    bool looking = true;
    std::string address, user, password;
    enum Check { none, checking, ok, bad } check = none;
    std::string check_text;
    bool untrusted = false, trust = false;
    std::vector<std::pair<std::string, std::string>> nets{
        {"Libera.Chat", "irc.libera.chat"}, {"OFTC", "irc.oftc.net"}, {"EFnet", "irc.efnet.org"}, {"IRCnet", "open.ircnet.net"},
        {"Rizon", "irc.rizon.net"}, {"hackint", "irc.hackint.org"}, {"Snoonet", "irc.snoonet.org"}, {"Undernet", "irc.undernet.org"}};
    std::vector<bool> nets_on{true, true, false, false, false, false, false, false};
    std::string other_host, other_name;
    std::string persist_net = "Libera.Chat", account, account_pass;
    std::string status;
};

[[nodiscard]] inline Node bouncer_wizard(const Ui& u, const BouncerWizardState& s) {
    const Look& L = u.L;
    const Chrome& k = L.ui;
    using W = BouncerWizardState;
    std::vector<Node> page;
    const auto head = [&](std::string_view t) {
        page.push_back((text_owned(std::string{t}) | font(L.ui_size) | bold | fg(k.fg) | wrap_text).build());
    };
    const auto choice = [&](std::string_view title, std::string_view what, std::size_t i) {
        const auto id64 = node_id("bw-choice", i);
        const bool hov = u.hovered(id64), down = u.pressed(id64);
        Node b = (v(label(u, title) | bold, text_owned(std::string{what}) | font(L.ui_size) | fg(k.dim) | wrap_text)
                  | gap(2) | align(Align::start) | pad(8, 12) | radius(3) | border(1, k.borders)
                  | linear_gradient(mix(k.bg, colors::white, down ? 0.0f : hov ? 0.5f : 0.35f),
                                    mix(k.bg, colors::black, down ? 0.08f : 0.03f))).build();
        b.style().id = id64;
        b.style().cursor = CursorShape::arrow;
        return b;
    };
    bool next_shown = true, next_sens = true;
    std::string next = "_Next";
    switch (s.page) {
        case W::choose: {
            head("Stay in your channels when ircpp is closed");
            page.push_back(detail::para(u, "IRC only gives messages to people who are connected. To get everything said while your "
                                           "computer is off, something has to stay connected for you."));
            if (s.looking) page.push_back(detail::para(u, "Looking for bouncers on this computer..."));
            for (std::size_t i = 0; i < s.detected.size(); ++i)
                page.push_back(button(u, "bw-found", "Use " + s.detected[i], {.min_width = 85}, i));
            page.push_back(choice("I _have a bouncer",
                                  "On another computer, or one a friend or service runs for you. You'll need its address and your login.", 0));
            page.push_back(choice("_Keep me online on my network",
                                  "Some networks can keep you connected themselves (ones running Ergo). Needs an account there.", 1));
            page.push_back(choice("_What's a bouncer?", "How it works, and how to get one.", 2));
            next_shown = false;
            break;
        }
        case W::bouncer: {
            head("Your bouncer");
            page.push_back(detail::form(u, {{"_Address:", entry(u, "bw-entry", s.address, {.placeholder = "bnc.example.org:6697", .focused = true}, 0)},
                                            {"_User name:", entry(u, "bw-entry", s.user, {}, 1)},
                                            {"_Password:", entry(u, "bw-entry", s.password, {.password = true}, 2)}}));
            page.push_back(detail::para(u, "The address is encrypted (TLS) unless you write irc:// in front or use port 6667. "
                                           "It's checked as you type."));
            if (s.check != W::none) {
                const std::string t = s.check == W::checking ? s.check_text
                                    : (s.check == W::ok ? "\u2713 " : "\u2717 ") + s.check_text;
                page.push_back((text_owned(t) | font(L.ui_size) | wrap_text
                                | fg(s.check == W::ok ? hex(0x2e7d32) : s.check == W::bad ? hex(0xc62828) : k.fg)).build());
            }
            if (s.untrusted) page.push_back(check(u, "bw-trust", s.trust, "It's mine, _trust this certificate"));
            next_sens = s.check == W::ok && (!s.untrusted || s.trust);
            break;
        }
        case W::networks: {
            head("Which networks should it stay on?");
            page.push_back(detail::para(u, "ircpp adds these on the bouncer when it connects. Ones it already has stay as they are; "
                                           "you can change them later with /bouncer or in the Network List."));
            std::vector<Node> nets;
            for (std::size_t i = 0; i < s.nets.size(); ++i) {
                const bool on = i < s.nets_on.size() && s.nets_on[i];
                Node c = check(u, "bw-net", on, s.nets[i].first, true, i);
                nets.push_back((h(node(std::move(c)), dim_label(u, s.nets[i].second)) | gap(8) | align(Align::center)).build());
            }
            page.push_back((v_list(std::move(nets), 2) | max_size(10000, 220) | clip).build());
            page.push_back(detail::form(u, {{"Another _one:", entry(u, "bw-other", s.other_host, {.placeholder = "irc.example.org"}, 0)},
                                            {"Its na_me:", entry(u, "bw-other", s.other_name, {.placeholder = "name, e.g. work"}, 1)}}));
            if (!s.status.empty()) page.push_back(detail::para(u, s.status, false));
            next = "Co_nnect";
            break;
        }
        case W::persist: {
            head("Keep me online on my network");
            page.push_back(detail::form(u, {{"N_etwork:", combo(u, "bw-pnet", s.persist_net)},
                                            {"_Your account:", entry(u, "bw-acct", s.account, {.focused = true}, 0)},
                                            {"Pa_ssword:", entry(u, "bw-acct", s.account_pass, {.password = true}, 1)}}));
            if (!s.status.empty()) page.push_back(detail::para(u, s.status, false));
            page.push_back(detail::para(u, "No account yet? Connect to the network and type /msg NickServ REGISTER password email"));
            next = "Co_nnect";
            next_sens = !s.account.empty() && !s.account_pass.empty();
            break;
        }
        case W::explain: {
            head("What's a bouncer?");
            page.push_back(detail::marked(u,
                "IRC only gives messages to people who are connected right then. When your computer is off or asleep, you're not "
                "in your channels, and what's said there is gone for you.", k.fg));
            page.push_back(detail::marked(u,
                "A <b>bouncer</b> is a small program on a computer that's always on: a cheap server, a Raspberry Pi, a home "
                "router. It stays in your channels for you and keeps what you missed. ircpp connects to the bouncer instead of "
                "the network, and you get it all when you come back, also on your phone.", k.fg));
            page.push_back(detail::marked(u,
                "<b>soju</b> is the easiest to run, <b>ZNC</b> the most used. Some communities and services give out bouncer "
                "accounts. And some networks (ones running Ergo) can keep you online themselves, with just an account.", k.fg));
            page.push_back((h(text<"soju.im"> | font(L.ui_size) | underline | fg(k.selected_bg),
                              text<"  \u00b7  "> | font(L.ui_size) | fg(k.fg),
                              text<"wiki.znc.in"> | font(L.ui_size) | underline | fg(k.selected_bg))).build());
            next_shown = false;
            break;
        }
    }
    std::vector<Node> btns;
    if (s.page != W::choose) btns.push_back(button(u, "bw-btn", "_Back", {.min_width = 85}, 0));
    btns.push_back(spacer().build());
    btns.push_back(button(u, "bw-btn", "_Cancel", {.min_width = 85}, 1));
    if (next_shown) btns.push_back(button(u, "bw-btn", next, {.is_default = true, .sensitive = next_sens, .min_width = 85}, 2));
    return (v(v_list(std::move(page), 8) | grow(1, 1) | min_size(0, 0) | fill_width(),
              h_list(std::move(btns), 6) | align(Align::center) | fill_width())
            | gap(10) | pad(12) | fill_both() | bg(k.bg)).build();
}

// ── the Bouncer window ──────────────────────────────────────────────────

struct BouncerNet {
    std::string name, host;
    bool on = false;          ///< kept on the bouncer
    bool up = false;          ///< connected there
    std::string state;        ///< "online" / "connecting" / "joining..."
    std::string nick = "ircpp", from = "Network List", login = "SASL";
};

struct BouncerWindowState {
    enum Kind { none, available, local, remote } kind = local;
    bool running = true;
    bool systemd = false;
    int tab = 0;
    std::vector<BouncerNet> nets;
    std::string note;
    // Channels
    std::string ch_network = "Libera.Chat";
    std::vector<std::pair<std::string, bool>> channels;   ///< (channel, detached)
    std::string ch_join;
    // Access
    bool remote_access = false, show_password = false;
    std::string password = "correct-horse-battery";
    // Storage
    int storage = 0;          ///< 0 database, 1 plain text files
};

[[nodiscard]] inline Node bouncer_window(const Ui& u, const BouncerWindowState& s) {
    const Look& L = u.L;
    const Chrome& k = L.ui;
    using K = BouncerWindowState;
    std::string head, sub;
    switch (s.kind) {
        case K::none:
            head = "<b>No bouncer yet</b>";
            sub = "Install soju from your system's packages (the package is called soju), then open this again: ircpp sets it "
                  "up and keeps it running. Using one on another computer: \"Use another bouncer...\" below.";
            break;
        case K::available:
            head = "<b>soju is installed</b>, not set up yet";
            sub = "Set it up and ircpp runs it for you, in its own folder, only reachable from this computer. Then switch on "
                  "the networks it should stay on.";
            break;
        case K::local:
            head = s.running ? "<b>Your bouncer is running</b>" : "<b>Your bouncer is stopped</b>";
            sub = s.running ? "The networks switched on stay connected when ircpp is closed, and you get what you missed when you "
                              "come back. Switching one off puts it back to connecting directly."
                            : "Start it and the networks switched on are online again.";
            break;
        case K::remote:
            head = "<b>Your bouncer</b>";
            sub = "It stays on your networks while ircpp is closed, and you get what you missed when you come back. Connect to "
                  "it here, and add or remove the networks it keeps you on.";
            break;
    }
    Node heading_row = s.kind == K::local
        ? (h(node(detail::marked(u, head, k.fg)) | grow(0, 1),
             text_owned(std::string{"soju, "} + (s.systemd ? "kept running by systemd" : "started by ircpp"))
                 | font(L.ui_size) | fg(k.fg.fade(0.6f)))
           | gap(8) | align(Align::center)).build()
        : detail::marked(u, head, k.fg);
    const bool local = s.kind == K::local;
    Node actions = (h(node(button(u, "bn-act", "_Set it up", {.sensitive = s.kind == K::available}, 0)),
                      node(button(u, "bn-act", "_Start", {.sensitive = local && !s.running}, 1)),
                      node(button(u, "bn-act", "S_top", {.sensitive = local && s.running}, 2)),
                      node(button(u, "bn-act", "_Remove...", {.sensitive = local}, 3)))
                    | gap(6)).build();
    // the pages
    Node tab_page;
    if (s.tab == 0) {
        std::vector<Node> rows;
        for (std::size_t i = 0; i < s.nets.size(); ++i) {
            const BouncerNet& n = s.nets[i];
            std::vector<Node> info;
            info.push_back((text_owned(n.name) | font(L.ui_size) | bold | fg(k.fg)).build());
            if (!n.on) info.push_back(Node(dim_label(u, "connects directly (" + n.host + ")")));
            else {
                info.push_back((h(text<"\u25CF"> | font(L.ui_size) | fg(n.up ? hex(0x2e7d32) : hex(0xc62828)),
                                  dim_label(u, n.state)) | gap(4)).build());
                info.push_back((h(dim_label(u, "as"), text_owned(n.nick) | font(L.ui_size) | bold | fg(k.dim),
                                  text_owned("(" + n.from + "), " + n.login) | font(L.ui_size) | fg(k.dim.fade(0.6f))) | gap(4)).build());
            }
            std::vector<Node> row;
            row.push_back((v_list(std::move(info)) | grow(1, 1) | min_size(0, 0)).build());
            if (n.on) row.push_back(button(u, "bn-login", "Nick and login...", {}, i));
            row.push_back(switch_toggle(u, "bn-switch", n.on, i));
            rows.push_back((h_list(std::move(row), 10) | align(Align::center) | fill_width()).build());
        }
        if (rows.empty())
            rows.push_back(detail::para(u, "No networks to put on it yet: mark the ones you use as a favorite in the Network List, "
                                           "or open this from a network's tab."));
        tab_page = frame(u, (v_list(std::move(rows), 8) | pad(4) | fill_both() | bg(k.base)).build());
    } else if (s.tab == 1) {
        std::vector<Node> rows;
        for (std::size_t i = 0; i < s.channels.size(); ++i)
            rows.push_back((h(text_owned(s.channels[i].first) | font(L.ui_size) | fg(k.fg) | grow(1, 1),
                              node(check(u, "bn-det", s.channels[i].second, "Detached", true, i)),
                              node(button(u, "bn-leave", "Leave", {}, i)))
                            | gap(8) | align(Align::center) | fill_width()).build());
        if (rows.empty()) rows.push_back(detail::para(u, "It isn't in any channel on this network."));
        tab_page = (v(h(label(u, "_Network:"), node(combo(u, "bn-chnet", s.ch_network, true, 200))) | gap(6) | align(Align::center),
                      node(detail::para(u, "The channels the bouncer stays in, with ircpp open or not.")),
                      node(frame(u, (v_list(std::move(rows), 4) | pad(4) | fill_both() | bg(k.base)).build())) | grow(1, 1) | min_size(0, 0),
                      h(node(entry(u, "bn-join", s.ch_join, {.placeholder = "#channel"})), node(button(u, "bn-joinbtn", "_Join"))) | gap(6))
                    | gap(8) | pad(8) | fill_both()).build();
    } else if (s.tab == 2) {
        tab_page = (v(node(detail::para(u, "For the bouncer ircpp runs on this computer. A bouncer elsewhere is set up where it runs.")),
                      node(detail::marked(u, "<b>Connecting to it</b>", k.fg)),
                      h(label(u, "_Password:"), node(entry(u, "bn-pw", s.password, {.password = !s.show_password})),
                        node(check(u, "bn-show", s.show_password, "S_how")), node(button(u, "bn-change", "C_hange")))
                          | gap(6) | align(Align::center),
                      node(detail::para(u, "ircpp uses it for you; you need it to log in from another app.")),
                      node(detail::marked(u, "<b>Other devices</b>", k.fg)),
                      node(check(u, "bn-remote", s.remote_access, "Let my _phone and other computers connect to it")),
                      node(detail::para(u, s.remote_access ? "Reachable on port 6697 from your network."
                                                           : "Only ircpp and other apps on this computer can reach it.")),
                      node(detail::marked(u, "<b>Keeping it running</b>", k.fg)),
                      node(check(u, "bn-systemd", s.systemd, "Start it with the _computer (systemd keeps it running)")),
                      node(detail::para(u, "Off: ircpp starts it when you open ircpp, and it keeps running after you close it.")))
                    | gap(6) | pad(8) | fill_both()).build();
    } else {
        tab_page = (v(node(detail::marked(u, "<b>What it keeps</b>", k.fg)),
                      node(radio(u, "bn-store", s.storage == 0, "In the bouncer's _database (search and missed messages work)", true, 0)),
                      node(radio(u, "bn-store", s.storage == 1, "As plain _text files, one per channel and day", true, 1)),
                      spacer(),
                      h(spacer(), node(button(u, "bn-store-btn", "Re_load", {}, 0)), node(button(u, "bn-store-btn", "Sa_ve", {.is_default = true}, 1)))
                          | gap(6))
                    | gap(6) | pad(8) | fill_both()).build();
    }
    Node tabs = (v(node(notebook_tabs(u, "bn-tab", {"Net_works", "C_hannels", "_Access", "St_orage"}, static_cast<std::size_t>(s.tab))),
                   node(std::move(tab_page)) | grow(1, 1) | min_size(0, 0))
                 | grow(1, 1) | min_size(0, 0)).build();
    return (v(node(std::move(heading_row)),
              node(detail::para(u, sub)),
              node(std::move(actions)),
              node(std::move(tabs)),
              node(Node(text_owned(s.note) | font(L.ui_size) | fg(k.fg) | wrap_text)),
              h(node(button(u, "bn-other", s.kind == K::remote ? "_Add another bouncer..." : "Use _another bouncer...")),
                spacer(), node(button(u, "bn-close", "_Close", {.min_width = 85}))) | align(Align::center) | fill_width())
            | gap(8) | pad(12) | fill_both() | bg(k.bg)).build();
}

/// "Add a network to the bouncer".
[[nodiscard]] inline Node bouncer_add_network(const Ui& u, std::string_view name, std::string_view addr, std::string_view note_ = {}) {
    const Chrome& k = u.L.ui;
    return (v(node(detail::marked(u, "<b>Which network should it stay on?</b>", k.fg)),
              node(detail::form(u, {{"_Name:", entry(u, "ba-entry", name, {.focused = true}, 0)},
                                    {"_Address:", entry(u, "ba-entry", addr, {}, 1)}}, 80)),
              node(detail::para(u, "Encrypted (TLS, port 6697) unless you write irc:// in front or use port 6667.")),
              node(detail::para(u, note_, false)),
              spacer(),
              h(spacer(), node(button(u, "ba-btn", "Ca_ncel", {.min_width = 85}, 0)),
                node(button(u, "ba-btn", "A_dd", {.is_default = true, .sensitive = !addr.empty(), .min_width = 85}, 1))) | gap(6))
            | gap(8) | pad(12) | fill_both() | bg(k.bg)).build();
}

// ── Stay online ──────────────────────────────────────────────────────────────
//
// One window for staying in your channels while ircpp is closed:
//
//   0 choose      your bouncers (if any), then: I have a bouncer / Keep me
//                 online on my network / What's a bouncer?
//   1 bouncer     address, user, password; checked as you type (soju? ZNC?
//                 the password right? a certificate to trust?)
//   2 networks    what the bouncer is on, popular networks to add (soju),
//                 another one by address
//   3 network     keep me online on a network that can (Ergo): which, the
//                 account, its password; checked when picked
//   4 explain     what a bouncer is, where to get one

/// A network on the networks page.
struct BncNet {
    std::string name, host;
    bool on_bouncer = false;   ///< the bouncer has it already
    bool chosen = false;       ///< get an entry (and, if new, have the bouncer join it)
};

/// A bouncer already set up (Network List entries that go through it).
struct BncMine {
    std::string host;                 ///< host:port
    std::vector<std::string> nets;    ///< its entries
    int online = 0;                   ///< how many of them are connected
    bool forget_armed = false;        ///< Forget pressed once
};

enum class BncStatus { none, wait, ok, no };

/// Everything the window shows.
struct StayOnline {
    int step = 0;
    std::string host, user, password, other_host, other_name, account, ppass;
    BncStatus status = BncStatus::none;
    std::string status_text;
    bool cert_bad = false, trust = false;
    bool can_next = false;       ///< step 1: checked and good
    bool busy = false;           ///< step 2: adding networks on the bouncer
    std::string kind;            ///< "soju" / "znc" once checked
    std::vector<BncNet> nets;
    std::vector<std::string> pnets;   ///< step 3: the Network List
    int pnet = -1;
    BncStatus pstatus = BncStatus::none;
    std::string pstatus_text;
    std::vector<BncMine> mine;
};

/// The window's parts: choices "so-choice" 0..2, buttons "so-btn" (0 Back,
/// 1 Cancel, 2 Next/Connect), entries "bnc-entry" 0..6 (address, user,
/// password, another host, its name, account, account password), the
/// trust switch "so-trust", network switches "so-net" i, networks to keep
/// online "so-pnet" i, links "so-link" i, your bouncers "so-mine-c" i
/// (Connect) and "so-mine-f" i (Forget).
[[nodiscard]] inline Node stay_online(const Ui& u, const StayOnline& s, const std::array<EntryOpts, 7>& entries) {
    const Look& L = u.L;
    const Chrome& k = L.ui;
    const Rgb dim = k.fg.fade(0.6f);
    const float small = std::round(L.ui_size * 0.88f);
    const Rgb card_bg = L.gtk2() ? k.base : paint::raised(L);
    const Rgb rule = L.modern() ? paint::hair(L, 0.08f) : k.borders.fade(0.5f);
    const Rgb ok_ink = L.dark ? hex(0x4cc38a) : hex(0x1f8a4c);
    const auto card = [&](std::vector<Node> rows) {
        std::vector<Node> out;
        for (std::size_t i = 0; i < rows.size(); ++i) {
            if (i > 0) out.push_back((h(box() | height(1) | grow() | bg(rule)) | pad(0, 0, 0, 14) | fill_width()).build());
            out.push_back(std::move(rows[i]));
        }
        return (v_list(std::move(out)) | fill_width() | radius(L.r(L.modern() ? 10.0f : L.skin->radius)) | bg(card_bg)
                | border(1, L.modern() ? paint::hair(L, 0.1f) : k.borders) | clip).build();
    };
    const auto para = [&](std::string_view t, Rgb ink) { return Node(text_owned(std::string{t}) | font(L.ui_size) | fg(ink) | wrap_text); };
    const auto ent = [&](int i, const std::string& v, std::string ph, bool password = false) {
        EntryOpts o = entries[static_cast<std::size_t>(i)];
        o.placeholder = std::move(ph);
        o.password = password;
        o.width = 250;
        return entry(u, "bnc-entry", v, o, static_cast<std::size_t>(i));
    };
    const auto form_row = [&](std::string_view label_, Node control) {
        return (h(label_c(u, label_, k.fg) | grow(1, 1) | min_size(0, 0), node(std::move(control)))
                | gap(16) | align(Align::center) | pad(8, 14) | min_size(0, 46) | fill_width()).build();
    };
    // a status line: a coloured mark and what it says
    const auto status = [&](BncStatus st, const std::string& t) {
        if (st == BncStatus::none || t.empty()) return gap_box(0, 0);
        const Rgb ink = st == BncStatus::ok ? ok_ink : st == BncStatus::no ? k.destructive : dim;
        const char* mark = st == BncStatus::ok ? "\u2713" : st == BncStatus::no ? "\u2715" : "\u2026";
        return (h(h(text_owned(mark) | font(L.ui_size) | bold | fg(ink)) | center | size(20, 20) | radius(L.r(999)) | bg(ink.fade(0.14f)),
                  text_owned(t) | font(L.ui_size) | fg(st == BncStatus::wait ? dim : k.fg) | wrap_text | grow(1, 1) | min_size(0, 0))
                | gap(10) | align(Align::start) | pad(10, 12) | radius(L.r(8)) | bg(ink.fade(0.07f)) | fill_width()).build();
    };
    const auto heading = [&](std::string_view t, std::string_view sub) {
        return (h(node(logo(44)),
                  v(text_owned(std::string{t}) | font(L.ui_size * 1.3f) | bold | fg(k.fg),
                    text_owned(std::string{sub}) | font(small) | fg(dim) | wrap_text)
                      | gap(3) | grow(1, 1) | min_size(0, 0))
                | gap(12) | align(Align::center) | fill_width()).build();
    };
    const auto section = [&](std::string_view t) {
        return Node(text_owned(std::string{t}) | font(small) | bold | fg(dim) | margin(4, 0, 0, 4));
    };

    std::vector<Node> col;
    std::vector<Node> buttons;
    const auto btn = [&](std::string_view t, std::size_t i, bool dflt = false, bool sensitive = true) {
        buttons.push_back(button(u, "so-btn", t, {.is_default = dflt, .sensitive = sensitive, .min_width = 88}, i));
    };
    switch (s.step) {
        case 0: {
            col.push_back(heading("Stay in your channels", "IRC only gives you the messages sent while you're connected. "
                                                          "Something has to stay connected for you when ircpp is closed."));
            if (!s.mine.empty()) {
                col.push_back(section("Your bouncers"));
                std::vector<Node> rows;
                for (std::size_t i = 0; i < s.mine.size(); ++i) {
                    const BncMine& b = s.mine[i];
                    std::string nets;
                    for (const auto& n : b.nets) nets += (nets.empty() ? "" : ", ") + n;
                    const bool on = b.online > 0;
                    rows.push_back((h(h(box() | size(8, 8) | radius(L.r(999)) | bg(on ? ok_ink : k.fg.fade(0.3f))) | center | size(14, 14),
                                      v(label_c(u, b.host, k.fg) | bold,
                                        text_owned(std::format("{} \u00b7 {}", on ? std::format("{} of {} connected", b.online, b.nets.size())
                                                                                  : std::string{"not connected"}, nets))
                                            | font(small) | fg(dim) | ellipsis)
                                          | gap(2) | grow(1, 1) | min_size(0, 0),
                                      node(button(u, "so-mine-c", on ? "Disconnect" : "Connect", {.min_width = 0}, i)),
                                      node(button(u, "so-mine-f", b.forget_armed ? "Forget, sure?" : "Forget",
                                                  {.destructive = b.forget_armed, .min_width = 0}, i)))
                                    | gap(10) | align(Align::center) | pad(10, 14) | fill_width()).build());
                }
                col.push_back(card(std::move(rows)));
                col.push_back(section("Add another"));
            }
            const auto choice = [&](std::size_t i, std::string_view glyph, std::string_view title, std::string_view what) {
                const bool hov = u.hov("so-choice", i);
                Node c = (h(h(text_owned(std::string{glyph}) | font(L.ui_size * 1.2f) | bold | fg(k.selected_bg)) | center | size(36, 36)
                              | radius(L.r(10)) | bg(k.selected_bg.fade(0.12f)),
                            v(label_c(u, title, k.fg) | bold, text_owned(std::string{what}) | font(small) | fg(dim) | wrap_text)
                                | gap(3) | grow(1, 1) | min_size(0, 0),
                            node(chevron('r', k.fg.fade(0.45f), 14)))
                          | gap(12) | align(Align::center) | pad(12, 14) | fill_width()
                          | bg(hov ? k.fg.fade(0.04f) : card_bg.fade(0.0f))).build();
                c.style().id = node_id("so-choice", i);
                c.style().cursor = CursorShape::arrow;
                return c;
            };
            std::vector<Node> choices;
            choices.push_back(choice(0, "\u21c4", "I have a bouncer",
                                     "soju or ZNC, on a server, a friend's, or a service. You'll need its address and your login."));
            choices.push_back(choice(1, "\u221e", "Keep me online on my network",
                                     "Some networks (ones running Ergo) keep you connected themselves. Needs an account there."));
            choices.push_back(choice(2, "?", "What's a bouncer?", "How it works, and how to get one."));
            col.push_back(card(std::move(choices)));
            btn("Close", 1, true);
            break;
        }
        case 1: {
            col.push_back(heading("Your bouncer", "Its address, and your user name and password on the bouncer (not on the network)."));
            col.push_back(card({form_row("Address", ent(0, s.host, "bnc.example.org:6697")),
                                form_row("User name", ent(1, s.user, "your bouncer login")),
                                form_row("Password", ent(2, s.password, "", true))}));
            col.push_back(Node(text_owned("Encrypted (TLS) unless you write irc:// in front or use port 6667. Checked as you type.")
                               | font(small) | fg(dim) | wrap_text | margin(0, 4)));
            col.push_back(status(s.status, s.status_text));
            if (s.cert_bad)
                col.push_back(card({form_row("It's mine: trust this certificate", switch_(u, "so-trust", s.trust))}));
            btn("Back", 0);
            btn("Cancel", 1);
            btn("Next", 2, true, s.can_next);
            break;
        }
        case 2: {
            const bool soju = s.kind == "soju";
            col.push_back(heading("Which networks should it stay on?",
                                  soju ? "The ticked ones get an entry in your Network List. New ones are added on the bouncer."
                                       : "The ticked ones get an entry in your Network List. Add networks on ZNC with *controlpanel."));
            std::vector<Node> on, add;
            for (std::size_t i = 0; i < s.nets.size(); ++i) {
                const BncNet& n = s.nets[i];
                Node r = (h(v(label_c(u, n.name, k.fg), text_owned(n.on_bouncer ? std::string{"on your bouncer"} : n.host)
                                                          | font(small) | fg(n.on_bouncer ? ok_ink : dim))
                                | gap(2) | grow(1, 1) | min_size(0, 0),
                              node(switch_(u, "so-net", n.chosen, !s.busy, i)))
                          | gap(12) | align(Align::center) | pad(8, 14) | min_size(0, 46) | fill_width()).build();
                (n.on_bouncer ? on : add).push_back(std::move(r));
            }
            // the page can be long: it scrolls
            std::vector<Node> inner;
            if (!on.empty()) { inner.push_back(section("On your bouncer")); inner.push_back(card(std::move(on))); }
            if (!add.empty()) { inner.push_back(section("Add")); inner.push_back(card(std::move(add))); }
            if (soju) {
                inner.push_back(section("Another one"));
                inner.push_back(card({form_row("Address", ent(3, s.other_host, "irc.example.org")),
                                      form_row("Its name", ent(4, s.other_name, "e.g. work"))}));
            }
            if (on.empty() && add.empty() && !soju)
                inner.push_back(para("Your ZNC has no networks yet. Add one on it (/msg *controlpanel AddNetwork), or connect to it as it is.", dim));
            const ScrollState* sc = u.scroll_for("so-nets");
            Node list = (v_list(std::move(inner), 8) | fill_width()).build();
            if (sc != nullptr) {
                Node area = (v(node(std::move(list))) | align(Align::start) | scroll(*sc) | grow(1, 1) | min_size(0, 0) | clip).build();
                area.style().id = node_id("so-nets-area");
                list = (z(node(std::move(area)) | size(pct(100), pct(100)), node(vscroll_indicator(u, *sc, k.fg, {})))
                        | grow(1, 1) | min_size(0, 0) | fill_width()).build();
            }
            col.push_back(std::move(list));
            col.push_back(status(s.status, s.status_text));
            btn("Back", 0, false, !s.busy);
            btn("Cancel", 1);
            btn(s.busy ? "Connecting\u2026" : "Connect", 2, true, !s.busy);
            break;
        }
        case 3: {
            col.push_back(heading("Keep me online on my network",
                                  "Networks running Ergo can stay connected for you when you're logged in to your account."));
            col.push_back(section("Network"));
            std::vector<Node> rows;
            for (std::size_t i = 0; i < s.pnets.size(); ++i) {
                const bool sel = static_cast<int>(i) == s.pnet, hov = u.hov("so-pnet", i);
                Node r = (h(label_c(u, s.pnets[i], sel ? k.selected_fg : k.fg) | grow(1, 1) | min_size(0, 0),
                            sel ? Node(text<"\u2713"> | font(L.ui_size) | bold | fg(k.selected_fg)) : gap_box(0, 0))
                          | align(Align::center) | pad(0, 14) | height(36) | fill_width()
                          | bg(sel ? k.selected_bg : hov ? k.fg.fade(0.05f) : card_bg.fade(0.0f))).build();
                r.style().id = node_id("so-pnet", i);
                r.style().cursor = CursorShape::arrow;
                rows.push_back(std::move(r));
            }
            if (rows.empty()) rows.push_back((h(para("Your Network List is empty: add the network there first.", dim)) | pad(10, 14)).build());
            const ScrollState* sc = u.scroll_for("so-pnets");
            Node list = card(std::move(rows));
            if (sc != nullptr && s.pnets.size() > 5) {
                Node area = (v(node(std::move(list))) | align(Align::start) | scroll(*sc) | height(5 * 37.0f) | fill_width() | clip).build();
                area.style().id = node_id("so-pnets-area");
                list = std::move(area);
            }
            col.push_back(std::move(list));
            col.push_back(status(s.pstatus, s.pstatus_text));
            col.push_back(card({form_row("Your account", ent(5, s.account, "your NickServ account")),
                                form_row("Password", ent(6, s.ppass, "", true))}));
            col.push_back(Node(text_owned("No account yet? Connect, then /msg NickServ REGISTER <password> <email>.")
                               | font(small) | fg(dim) | wrap_text | margin(0, 4)));
            btn("Back", 0);
            btn("Cancel", 1);
            btn("Connect", 2, true, s.pstatus == BncStatus::ok && !s.account.empty() && !s.ppass.empty());
            break;
        }
        default: {
            col.push_back(heading("What's a bouncer?", "A small program that stays on IRC for you."));
            col.push_back(card({(v(para("IRC only gives messages to people who are connected right then. When your computer is off or "
                                        "asleep, you're not in your channels, and what's said there is gone for you.", k.fg),
                                   para("A bouncer runs on a computer that's always on: a small server, a Raspberry Pi, a home router. "
                                        "It stays in your channels and keeps what you missed. ircpp connects to the bouncer instead of "
                                        "the network, and you get it all when you come back, on your phone too.", k.fg),
                                   para("soju is the easiest to run, ZNC the most used. Some communities and services give out bouncer "
                                        "accounts. And networks running Ergo can keep you online themselves, with just an account.", k.fg))
                                 | gap(10) | pad(14) | fill_width()).build()}));
            std::vector<Node> links;
            const char* names[] = {"soju.im", "wiki.znc.in", "ergo.chat"};
            for (std::size_t i = 0; i < 3; ++i) {
                const bool hot = u.hov("so-link", i);
                Node l = hot ? Node(text_owned(names[i]) | font(L.ui_size) | fg(k.selected_bg) | underline)
                             : Node(text_owned(names[i]) | font(L.ui_size) | fg(k.selected_bg));
                Node w = (h(node(std::move(l))) | pad(3, 6) | radius(L.r(5)) | bg(hot ? k.selected_bg.fade(0.1f) : k.bg.fade(0.0f))).build();
                w.style().id = node_id("so-link", i);
                w.style().cursor = CursorShape::pointer;
                links.push_back(std::move(w));
            }
            col.push_back((h_list(std::move(links), 8) | fill_width()).build());
            btn("Back", 0, true);
            break;
        }
    }
    // the step's content scrolls on page 2; elsewhere it's short enough
    Node body = (v_list(std::move(col), 12) | grow(1, 1) | min_size(0, 0) | fill_width()).build();
    std::vector<Node> bar;
    bar.push_back(spacer());
    for (Node& b : buttons) bar.push_back(std::move(b));
    return (v(node(std::move(body)),
              h_list(std::move(bar), 8) | margin(12, 0, 0, 0) | fill_width())
            | pad(18, 20) | fill_both() | bg(k.bg)).build();
}

}  // namespace ircpp::ui
