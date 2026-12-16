#pragma once
// demo.hpp — sample state for the gallery and the tests: a session on
// Libera.Chat in #ircpp, and every other window filled in. Plus the
// little bit of behaviour the gallery's live window has (pick a channel,
// open a menu, type, scroll) — the routing an app built on ircpp would do.

#include <ircpp/all.hpp>

#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace demo_state {

using namespace ircpp;

// ── text events, in the classic default formats ──────────────

inline std::string col(int c) { return "\003" + std::string(c < 10 ? "0" : "") + std::to_string(c); }
inline std::string nick_c(std::string_view n) { return col(nick_color_index(n)) + std::string{n}; }
/// Channel Message: %C18%H<%H$4$1%C18%H>%H%O$t$2
inline std::string msg(std::string_view n, std::string_view text, std::string_view mode = {}) {
    return col(18) + "\010<\010" + std::string{mode} + nick_c(n) + col(18) + "\010>\010\017\t" + std::string{text};
}
/// Your Message: %C20%H<%H$4$1%H>%H%O%C30$t$2%O
inline std::string mine(std::string_view n, std::string_view text) {
    return col(20) + "\010<\010" + std::string{n} + "\010>\010\017" + col(30) + "\t" + std::string{text} + "\017";
}
/// Channel Msg Hilight: %C19%H<%H$4%B$1%B%H>%H$t$2%O
inline std::string hilight(std::string_view n, std::string_view text) {
    return col(19) + "\010<\010\002" + std::string{n} + "\002\010>\010\t" + std::string{text} + "\017";
}
/// Channel Action: %C18*$t%B$1%O $2
inline std::string action(std::string_view n, std::string_view text) {
    return col(18) + "*\t\002" + nick_c(n) + "\017 " + std::string{text};
}
/// Join: %C23*$t$1 ($3%C23) has joined
inline std::string join(std::string_view n, std::string_view host) {
    return col(23) + "*\t" + std::string{n} + " (" + std::string{host} + col(23) + ") has joined";
}
/// Part: %C24*$t$1 ($2%C24) has left
inline std::string part(std::string_view n, std::string_view host) {
    return col(24) + "*\t" + std::string{n} + " (" + std::string{host} + col(24) + ") has left";
}
/// Quit: %C24*$t$1 has quit ($2)
inline std::string quit(std::string_view n, std::string_view why) {
    return col(24) + "*\t" + std::string{n} + " has quit (" + std::string{why} + ")";
}
/// Topic: %C22*%O$tTopic for %C22$1%C is: $2%O
inline std::string topic(std::string_view chan, std::string_view t) {
    return col(22) + "*\017\tTopic for " + col(22) + std::string{chan} + "\003 is: " + std::string{t} + "\017";
}
/// Topic Creation: %C22*%O$tTopic for %C22$1%C set by %C26$2%C (%C24$3%O)
inline std::string topic_by(std::string_view chan, std::string_view by, std::string_view when) {
    return col(22) + "*\017\tTopic for " + col(22) + std::string{chan} + "\003 set by " + col(26) + std::string{by} +
           "\003 (" + col(24) + std::string{when} + "\017)";
}
/// Channel Mode Generic: %C22*%O$t%C26$1%O sets mode %C24$2$3%O on %C22$4%O
inline std::string mode(std::string_view who, std::string_view m, std::string_view chan) {
    return col(22) + "*\017\t" + col(26) + std::string{who} + "\017 sets mode " + col(24) + std::string{m} + "\017 on " +
           col(22) + std::string{chan} + "\017";
}
/// Change Nick: %C24*%O$t%C28$1%O is now known as %C18$2%O
inline std::string nickchange(std::string_view a, std::string_view b) {
    return col(24) + "*\017\t" + col(28) + std::string{a} + "\017 is now known as " + col(18) + std::string{b} + "\017";
}

// ── the session ──────────────────────────────────────────────────────

inline std::vector<ChatLine> sample_chat() {
    std::vector<ChatLine> l;
    const auto add = [&](std::string stamp, std::string text) { l.push_back({std::move(stamp) + " ", std::move(text)}); };
    l.push_back({"", "Tuesday, 14 October", true});
    add("09:58", join("ircpp", "~ircpp@user/ircpp"));
    add("09:58", topic("#ircpp", "ircpp 0.1.0 is out \00302\002https://github.com/1ay1/ircpp\017 | IRC in C++, drawn by mayag | be nice"));
    add("09:58", topic_by("#ircpp", "ayush", "Mon Oct 13 21:04:11 2026"));
    add("10:02", msg("alice", "morning all"));
    add("10:02", msg("bob", "o/ alice"));
    add("10:03", action("carol", "waves"));
    add("10:04", msg("alice", "did anyone try the new chathistory catch-up? it filled in the whole night for me"));
    add("10:04", msg("dave", "yes, on soju. \"While you were away\" then the lines, then \"N messages you missed\" \u2014 nice"));
    add("10:05", join("erin", "~erin@2001:db8::42"));
    add("10:06", msg("erin", "is there a way to put the user list on the left like in xchat?"));
    add("10:06", msg("bob", "View \u2192 ... no, Settings \u2192 Preferences \u2192 User list \u2192 \"Show user list at\"", "@"));
    add("10:07", mine("ircpp", "or right-drag the divider; it remembers"));
    add("10:08", msg("frank", "\00304red\003, \00303green\003, \00302\002bold blue\002\003 and \037underlined\037 still work in the topic too"));
    add("10:09", mode("ChanServ", "+o", "#ircpp"));
    add("10:11", hilight("grace", "ircpp: the macOS build feels native now, thanks"));
    add("10:12", quit("heidi", "Ping timeout: 245 seconds"));
    add("10:12", nickchange("ivan", "ivan_away"));
    add("10:13", msg("alice", "the marker line shows where I stopped reading \u2014 handy"));
    add("10:14", part("judy", "~judy@user/judy"));
    add("10:15", msg("dave", "anyone seen the new / command list? type / in the input box"));
    add("10:15", msg("carol", "\0036\002+1\002\003 it explains every command in plain words"));
    return l;
}

inline std::vector<User> sample_users() {
    std::vector<User> u{
        {"ChanServ", Prefix::op, false, "ChanServ@services.libera.chat"},
        {"ayush", Prefix::founder, false, "~ayush@user/ayush"},
        {"bob", Prefix::op, false, "~bob@user/bob"},
        {"alice", Prefix::halfop, false, "~alice@user/alice"},
        {"carol", Prefix::voice, false, "~carol@user/carol"},
        {"ircpp", Prefix::none, false, "~ircpp@user/ircpp"},
        {"dave", Prefix::none, false, "~dave@192.0.2.17"},
        {"erin", Prefix::none, false, "~erin@2001:db8::42"},
        {"frank", Prefix::none, false, "~frank@user/frank"},
        {"grace", Prefix::voice, false, "~grace@user/grace"},
        {"ivan_away", Prefix::none, true, "~ivan@user/ivan"},
        {"kim", Prefix::none, false, "~kim@user/kim"},
        {"leo", Prefix::none, true, "~leo@user/leo"},
        {"mallory", Prefix::none, false, "~mal@198.51.100.4"},
        {"nina", Prefix::none, false, "~nina@user/nina"},
        {"oscar", Prefix::none, false, "~oscar@user/oscar"},
        {"peggy", Prefix::none, false, "~peggy@user/peggy"},
        {"quentin", Prefix::none, false, "~q@user/quentin"},
        {"rupert", Prefix::none, false, "~rupert@user/rupert"},
        {"sybil", Prefix::none, false, "~sybil@user/sybil"},
        {"trent", Prefix::none, false, "~trent@user/trent"},
        {"victor", Prefix::none, false, "~victor@user/victor"},
        {"walter", Prefix::none, false, "~walter@user/walter"},
    };
    std::sort(u.begin(), u.end(), user_before);
    return u;
}

inline std::vector<ChanItem> sample_chans() {
    return {
        {"Libera.Chat", ChanKind::server},
        {"#ircpp", ChanKind::channel, 0},
        {"#hexchat", ChanKind::channel, 0, Activity::message, 12},
        {"#linux", ChanKind::channel, 0, Activity::data},
        {"#soju", ChanKind::channel, 0},
        {"alice", ChanKind::dialog, 0, Activity::highlight, 2, 2},
        {"OFTC", ChanKind::server},
        {"#debian", ChanKind::channel, 6, Activity::message, 3},
        {"#oftc", ChanKind::channel, 6},
        {"#a-really-long-channel-name-here", ChanKind::channel, 6, Activity::highlight, 5, 1},
    };
}

struct State {
    Prefs prefs;
    MainWindowState win;
    NetworkListState netlist;
    NetworkEditState netedit;
    PrefsState prefs_win;
    ChannelListState chanlist;
    std::vector<std::vector<std::string>> bans;
    std::vector<std::vector<std::string>> transfers;
};

inline State make() {
    State s;
    s.prefs.pane_left = 150;
    s.prefs.pane_right = 140;
    MainWindowState& w = s.win;
    w.chans = sample_chans();
    w.current = 1;
    SessionView& v = w.sess;
    v.topic = "ircpp 0.1.0 is out https://github.com/1ay1/ircpp | IRC in C++, drawn by mayag | be nice";
    v.chat.lines = sample_chat();
    v.chat.marker_after = 17;
    v.chat.scroll.offset.y = 1.0e9f;   // stuck to the bottom: layout clamps it
    v.users = sample_users();
    v.input.nick = "ircpp";
    v.input.text = "";
    v.lag = 0.12f;
    v.throttle = 0.04f;

    s.netlist.networks = {"2600net", "AccessIRC", "AfterNET", "Aitvaras", "Anthrochat", "ARCNet", "AustNet", "AzzurraNet",
                          "Canternet", "ChatJunkies", "chat4all", "Libera.Chat", "OFTC", "Rizon", "Snoonet", "Undernet"};
    s.netlist.favourites = {11, 12};
    s.netlist.selected = 11;
    s.netedit.commands = {"MSG NickServ IDENTIFY hunter2"};

    s.chanlist.channels = {{"#archlinux", "2213", "Arch Linux | https://archlinux.org | Rules: https://wiki.archlinux.org/title/Code_of_conduct"},
                           {"#debian", "1532", "Debian GNU/Linux support | https://www.debian.org/support"},
                           {"#hexchat", "189", "the old HexChat channel"},
                           {"#libera", "1876", "Welcome to Libera Chat | https://libera.chat"},
                           {"#linux", "1102", "General Linux discussion and support"},
                           {"#ircpp", "42", "ircpp 0.1.0 is out | IRC in C++, drawn by mayag | be nice"},
                           {"#python", "2401", "Python 3 | https://docs.python.org | paste longer code with a pastebin"},
                           {"#soju", "211", "soju IRC bouncer | https://soju.im"},
                           {"#vim", "988", "Vim | :help"}};
    s.chanlist.selected = 5;
    s.chanlist.users_total = 26304;
    s.chanlist.channels_total = 812;
    s.bans = {{"Ban", "*!*@198.51.100.*", "ChanServ", "Mon Oct 13 21:04:11 2026"},
              {"Ban", "spammer!*@*", "bob", "Sun Oct 12 08:11:52 2026"},
              {"Ban", "*!*@user/troll", "ayush", "Fri Oct 10 17:30:02 2026"}};
    s.transfers = {{"\u2193", "Receiving", "ircpp-0.1.0.dmg", "18.2 MiB", "11.4 MiB", "62%", "840", "0:08", "alice"},
                   {"\u2191", "Done", "screenshot.png", "412 KiB", "412 KiB", "100%", "512", "-", "bob"},
                   {"\u2193", "Queued", "notes.txt", "3.1 KiB", "0 B", "0%", "0", "-", "carol"}};
    return s;
}

// ── the live window's behaviour ─────────────────────────────────────────

struct SelectChan { int i; };
struct ToggleExpand { int i; };
struct OpenMenu { int i; };
struct CloseMenu {};
struct MenuPick { int i; };
struct SelectUser { int i; };
struct TypeText { std::string s; };
struct Backspace {};
struct Send {};
struct ScrollChat { float dy; };
struct JumpBottom {};
struct PrefPage { int i; };
struct SelectNetwork { int i; };
using Action = std::variant<SelectChan, ToggleExpand, OpenMenu, CloseMenu, MenuPick, SelectUser, TypeText, Backspace,
                            Send, ScrollChat, JumpBottom, PrefPage, SelectNetwork>;

template <class G>
inline int which(const G& g, std::string_view id, int n) {
    for (int i = 0; i < n; ++i)
        if (g.node == node_id(id, static_cast<std::size_t>(i))) return i;
    return -1;
}

inline std::optional<Action> route_click(const State& s, const Clicked& c) {
    const MainWindowState& w = s.win;
    const int nmenus = static_cast<int>(main_menu(w.menu).size());
    if (int i = which(c, "menubar", nmenus); i >= 0) return i == w.menu_open ? Action{CloseMenu{}} : Action{OpenMenu{i}};
    if (w.menu_open >= 0) {
        const auto items = main_menu(w.menu)[static_cast<std::size_t>(w.menu_open)].items;
        if (int i = which(c, "menu", static_cast<int>(items.size())); i >= 0) return MenuPick{i};
        return CloseMenu{};
    }
    const int n = static_cast<int>(w.chans.size());
    if (int i = which(c, "tree-exp", n); i >= 0) return ToggleExpand{i};
    if (int i = which(c, "tree-row", n); i >= 0) return SelectChan{i};
    if (int i = which(c, "tab", n); i >= 0) return SelectChan{i};
    if (int i = which(c, "ulist", static_cast<int>(w.sess.users.size())); i >= 0) return SelectUser{i};
    if (c.node == node_id("chat", 1)) return JumpBottom{};
    if (int i = which(c, "pref-cat", 13); i >= 0) return PrefPage{i};
    if (int i = which(c, "nl-net", static_cast<int>(s.netlist.networks.size())); i >= 0) return SelectNetwork{i};
    return std::nullopt;
}

inline std::optional<Action> route_scroll(const State&, const Scrolled& sc) {
    if (sc.node == node_id("chat")) return ScrollChat{sc.delta.y};
    return std::nullopt;
}

inline std::optional<Action> route_key(const State& s, const KeyEvent& k) {
    if (k.key == Key::escape && s.win.menu_open >= 0) return CloseMenu{};
    if (k.key == Key::backspace) return Backspace{};
    if (k.key == Key::enter) return Send{};
    if (k.key == Key::page_up) return ScrollChat{300};
    if (k.key == Key::page_down) return ScrollChat{-300};
    return std::nullopt;
}

inline std::optional<Action> route_text(const State&, const TextEvent& t) {
    if (t.text.empty()) return std::nullopt;
    return TypeText{std::string{t.text}};
}

inline void apply_action(State& s, const Action& a) {
    MainWindowState& w = s.win;
    std::visit([&](const auto& x) {
        using T = std::decay_t<decltype(x)>;
        if constexpr (std::is_same_v<T, SelectChan>) {
            w.current = x.i;
            auto& c = w.chans[static_cast<std::size_t>(x.i)];
            c.activity = Activity::none; c.unread = 0; c.mentions = 0;
            w.sess.type = c.kind == ChanKind::server ? SessionView::server
                        : c.kind == ChanKind::dialog ? SessionView::dialog : SessionView::channel;
        } else if constexpr (std::is_same_v<T, ToggleExpand>) {
            auto& c = w.chans[static_cast<std::size_t>(x.i)];
            c.collapsed = !c.collapsed;
        } else if constexpr (std::is_same_v<T, OpenMenu>) {
            w.menu_open = x.i; w.sub_open = -1; w.menu_hover = -1;
        } else if constexpr (std::is_same_v<T, CloseMenu>) {
            w.menu_open = -1; w.sub_open = -1;
        } else if constexpr (std::is_same_v<T, MenuPick>) {
            const auto items = main_menu(w.menu)[static_cast<std::size_t>(w.menu_open)].items;
            const MenuEntry& e = items[static_cast<std::size_t>(x.i)];
            if (e.kind == MenuEntry::submenu) { w.sub_open = x.i; return; }
            const std::string l = mnemonic_strip(e.label);
            if (l == "Menu Bar") w.menu.menubar = !w.menu.menubar;
            else if (l == "Topic Bar") w.menu.topicbar = !w.menu.topicbar;
            else if (l == "User List") w.menu.userlist = !w.menu.userlist;
            else if (l == "User List Buttons") w.menu.ulist_buttons = !w.menu.ulist_buttons;
            else if (l == "Mode Buttons") w.menu.mode_buttons = !w.menu.mode_buttons;
            else if (l == "Marked Away") { w.menu.away = !w.menu.away; w.sess.input.away = w.menu.away; }
            w.menu_open = -1; w.sub_open = -1;
        } else if constexpr (std::is_same_v<T, SelectUser>) {
            w.sess.user_sel = {x.i};
        } else if constexpr (std::is_same_v<T, TypeText>) {
            w.sess.input.text += x.s;
            w.sess.cmd_open = !w.sess.input.text.empty() && w.sess.input.text[0] == '/' &&
                              w.sess.input.text.find(' ') == std::string::npos;
        } else if constexpr (std::is_same_v<T, Backspace>) {
            auto& t = w.sess.input.text;
            while (!t.empty() && (static_cast<unsigned char>(t.back()) & 0xC0) == 0x80) t.pop_back();
            if (!t.empty()) t.pop_back();
            w.sess.cmd_open = !t.empty() && t[0] == '/' && t.find(' ') == std::string::npos;
        } else if constexpr (std::is_same_v<T, Send>) {
            if (w.sess.input.text.empty()) return;
            w.sess.chat.lines.push_back({"10:16 ", mine(w.sess.input.nick, w.sess.input.text)});
            w.sess.input.text.clear();
            w.sess.cmd_open = false;
            w.sess.chat.scroll.offset.y = 1.0e9f;
        } else if constexpr (std::is_same_v<T, ScrollChat>) {
            w.sess.chat.scroll.scroll_by({0, x.dy});
        } else if constexpr (std::is_same_v<T, JumpBottom>) {
            w.sess.chat.scroll.offset.y = 1.0e9f;
            w.sess.chat.new_lines = 0;
        } else if constexpr (std::is_same_v<T, PrefPage>) {
            int k = 0;
            for (const auto& [g, pages] : pref_categories())
                for (const auto& p : pages)
                    if (k++ == x.i) s.prefs_win.page = p;
        } else if constexpr (std::is_same_v<T, SelectNetwork>) {
            s.netlist.selected = x.i;
        }
    }, a);
}

// ── scenes ──────────────────────────────────────────────────────────────

struct Scene { const char* name; Vec2 size; const char* what; };

inline const std::vector<Scene>& scenes() {
    static const std::vector<Scene> v{
        {"main", {960, 600}, "the main window: tree, chat, user list"},
        {"main-tabs", {960, 600}, "tabs at the bottom instead of the tree"},
        {"main-compact", {640, 400}, "the default 640x400 window, default pane sizes"},
        {"menu", {960, 600}, "View menu open, Channel Switcher submenu"},
        {"nick-menu", {960, 600}, "right-click on a nick"},
        {"cmd-popup", {960, 600}, "typing / in the input box"},
        {"bars", {960, 600}, "mode buttons, search bar, reply bar, typing, user list buttons, text meters"},
        {"scrolled", {960, 600}, "scrolled up: the jump-to-latest box"},
        {"controls", {720, 520}, "every control and its states"},
        {"network-list", {420, 560}, "Network List"},
        {"network-edit", {470, 600}, "Edit Network"},
        {"preferences", {760, 600}, "Preferences: Appearance"},
        {"prefs-input", {760, 640}, "Preferences: Input box"},
        {"prefs-colors", {760, 600}, "Preferences: Colors"},
        {"prefs-alerts", {760, 600}, "Preferences: Alerts"},
        {"channel-list", {640, 480}, "Channel List"},
        {"ban-list", {700, 300}, "Ban List"},
        {"file-transfers", {760, 280}, "Uploads and Downloads"},
        {"ignore-list", {500, 300}, "Ignore List"},
        {"about", {420, 380}, "About ircpp"},
        {"message", {420, 160}, "a message dialog"},
        {"confirm", {420, 150}, "a confirm dialog (destructive)"},
    };
    return v;
}

inline Node controls_sheet(const Ui& u) {
    const auto row = [&](std::string_view l, Node a) {
        return (h(dim_label(u, l) | width(140), node(std::move(a))) | gap(8) | align(Align::center)).build();
    };
    return (v(heading(u, "Buttons"),
              node(row("normal / default", (h(node(button(u, "b", "_Cancel", {.min_width = 85}, 0)),
                                              node(button(u, "b", "_OK", {.is_default = true, .min_width = 85}, 1)),
                                              node(button(u, "b", "_Remove", {.destructive = true, .min_width = 85}, 2)),
                                              node(button(u, "b", "Insensitive", {.sensitive = false}, 3))) | gap(6)).build())),
              node(row("flat / toggle", (h(node(button(u, "b", "Flat", {.flat = true}, 4)),
                                           node(button(u, "b", "Toggled", {.checked = true}, 5)),
                                           node(button(u, "b", "Connect", {.icon = tree_icon(TreeIcon::server, u.L.dark)}, 6))) | gap(6)).build())),
              heading(u, "Entries") | margin(8, 0, 0, 0),
              node(row("entry", (h(node(entry(u, "e", "irc.libera.chat", {.width = 180}, 0)),
                                   node(entry(u, "e", "focused", {.focused = true, .width = 140}, 1)),
                                   node(entry(u, "e", "", {.placeholder = "Find a network", .width = 140}, 2))) | gap(6)).build())),
              node(row("error / password", (h(node(entry(u, "e", "", {.error = true, .width = 180}, 3)),
                                              node(entry(u, "e", "hunter2", {.password = true, .width = 140}, 4)),
                                              node(entry(u, "e", "disabled", {.sensitive = false, .width = 140}, 5))) | gap(6)).build())),
              node(row("input box style", entry(u, "e", "hello \u2014 the chat font", {.input_style = true, .width = 320}, 6))),
              heading(u, "Choices") | margin(8, 0, 0, 0),
              node(row("check", (h(node(check(u, "c", true, "Use SSL", true, 0)), node(check(u, "c", false, "Auto-connect", true, 1)),
                                   node(check(u, "c", true, "Insensitive", false, 2))) | gap(12)).build())),
              node(row("radio", (h(node(radio(u, "r", true, "Tabs", true, 0)), node(radio(u, "r", false, "Tree", true, 1))) | gap(12)).build())),
              node(row("spin / combo", (h(node(spin(u, "s", "100")) | width(110), node(combo(u, "cb", "A-Z, ops first", true, 180))) | gap(6)).build())),
              heading(u, "Other") | margin(8, 0, 0, 0),
              node(row("meters", (v(node(meter(u, 0.35f, false)) | width(160), node(meter(u, 0.7f, true)) | width(160))).build())),
              node(row("notebook", notebook_tabs(u, "nb", {"Servers", "Autojoin channels", "Connect commands"}, 0, true))),
              node(row("user modes", (h(node(ulist_icon(Prefix::voice)), node(ulist_icon(Prefix::halfop)), node(ulist_icon(Prefix::op)),
                                        node(ulist_icon(Prefix::owner)), node(ulist_icon(Prefix::founder)), node(ulist_icon(Prefix::netop)))
                                      | gap(6)).build())),
              node(row("tree icons", (h(node(tree_icon(TreeIcon::server, u.L.dark)), node(tree_icon(TreeIcon::channel, u.L.dark)),
                                        node(tree_icon(TreeIcon::dialog, u.L.dark)), node(tree_icon(TreeIcon::util, u.L.dark)))
                                      | gap(6)).build())))
            | gap(6) | pad(16) | fill_both() | bg(u.L.ui.bg)).build();
}

/// The state a scene shows. Built once and kept in the model: the chat box
/// scrolls the model's ScrollState in place, so views must not draw copies.
inline State make_scene(std::string_view name, Vec2 size) {
    State st = make();
    MainWindowState& w = st.win;
    if (name == "main-compact") { st.prefs.pane_left = 128; st.prefs.pane_right = 100; }
    if (name == "main-tabs") { w.menu.tree = false; st.prefs.tab_pos = 6; }
    if (name == "menu") { w.menu_open = 1; w.menu_hover = 6; w.sub_open = 6; }
    if (name == "nick-menu") {
        w.popup = nick_menu("alice");
        w.popup_at = Vec2{size.x - 250, 140};
        w.popup_hover = 6; w.popup_sub = 6;
        w.sess.user_sel = {3};
    }
    if (name == "cmd-popup") {
        w.sess.input.text = "/j";
        w.sess.cmd_open = true;
        w.sess.cmd.items = {{"/JOIN", "<channel> [key]", "Join a channel", "Most used"},
                            {"/JUMPTO", "", "Open the Jump To window"},
                            {"/IGNORE", "<mask> <types..>", "Hide messages from someone", "People"},
                            {"/NOTIFY", "[nick]", "Tell you when someone comes online"}};
        w.sess.cmd.selected = 0;
        w.sess.cmd.details = "Join a channel, or several (#a,#b). With a key for channels that need one. Example: /join #ircpp";
    }
    if (name == "bars") {
        w.menu.mode_buttons = true;
        w.menu.ulist_buttons = true;
        w.sess.search_open = true;
        w.sess.search.query = "marker";
        w.sess.reply_open = true;
        w.sess.reply_nick = "alice";
        w.sess.reply_quote = "did anyone try the new chathistory catch-up?";
        w.sess.input.text = "it did for me, all of it";
        w.sess.input.typing = "alice is typing\u2026";
        w.sess.input.prefix = Prefix::voice;
        w.sess.chat.lines[19].selected = true;
        st.prefs.lagometer = 3;
        st.prefs.throttlemeter = 3;
    }
    if (name == "scrolled") {
        w.sess.chat.scroll.offset.y = 40;
        w.sess.chat.new_lines = 3;
        w.sess.chat.hover_url_line = 2;
    }
    if (name == "prefs-input") st.prefs_win.page = "Input box";
    if (name == "prefs-colors") st.prefs_win.page = "Colors";
    if (name == "prefs-alerts") st.prefs_win.page = "Alerts";
    return st;
}

inline Node scene_view(const Ui& u, const State& st, std::string_view name) {
    if (name == "controls") return controls_sheet(u);
    if (name == "network-list") return network_list(u, st.netlist);
    if (name == "network-edit") return network_edit(u, st.netedit);
    if (name.starts_with("pref")) return preferences(u, st.prefs_win);
    if (name == "channel-list") return channel_list(u, st.chanlist);
    if (name == "ban-list") return ban_list(u, st.bans, {1});
    if (name == "file-transfers") return file_transfers(u, st.transfers, 0);
    if (name == "ignore-list") {
        ListState ls;
        ls.rows = {{"*!*@198.51.100.*", "1", "1", "1", "1", "1", "1", "0"}, {"spammer!*@*", "1", "1", "0", "0", "0", "0", "0"}};
        ls.selected = {0};
        return utility_list(u, "ig", {{"Mask", 0, true}, {"Channel", 60, false, false, true}, {"Private", 60, false, false, true},
                                      {"Notice", 56, false, false, true}, {"CTCP", 50, false, false, true}, {"DCC", 44, false, false, true},
                                      {"Invite", 52, false, false, true}, {"Unignore", 66, false, false, true}},
                            ls, {"Add\u2026", "Delete", "Clear"});
    }
    if (name == "about") return about(u);
    if (name == "message")
        return message_dialog(u, "msg", "Unknown command. Try /help.", {{"_OK", true}});
    if (name == "confirm")
        return message_dialog(u, "msg", "Really remove network \"Libera.Chat\" and all its servers?",
                              {{"_Cancel", true}, {"_Remove", false, true}});
    return main_window(u, st.win);
}

}  // namespace demo_state
