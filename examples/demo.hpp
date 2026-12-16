#pragma once
// demo.hpp — sample state for the gallery and the tests: a session on
// Libera.Chat in #ircpp, and every other window filled in. Plus the
// little bit of behaviour the gallery's live window has (pick a channel,
// open a menu, type, scroll) — the routing an app built on ircpp would do.

#include <ircpp/ui.hpp>

#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace demo_state {

using namespace ircpp::ui;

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
    add("10:06", msg("erin", "is there a way to put the user list on the left like in the old clients?"));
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
    // the rest of a 42-user channel
    for (const char* n : {"xena", "yusuf", "zoe", "amir", "bea", "chen", "dmitri", "elif", "farah", "gus", "hana",
                          "igor", "jun", "kofi", "lars", "mei", "nico", "olga"})
        u.push_back({n, Prefix::none, std::string_view{n} == "gus", std::string{"~"} + n + "@user/" + n});
    std::sort(u.begin(), u.end(), user_before);
    return u;
}

inline std::vector<ChanItem> sample_chans() {
    return {
        {"Libera.Chat", ChanKind::server},
        {"#ircpp", ChanKind::channel, 0},
        {"#cpp", ChanKind::channel, 0, Activity::message, 12},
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
    std::string scene = "main";
    Prefs prefs;
    MainWindowState win;
    NetworkListState netlist;
    NetworkEditState netedit;
    PrefsState prefs_win;
    ChannelListState chanlist;
    std::vector<std::vector<std::string>> bans;
    std::vector<std::vector<std::string>> transfers;
    FriendsState friends;
    std::vector<std::string> urls;
    int url_sel = 1;
    ScrollState url_scroll{};
    std::vector<RawLine> raw;
    ScrollState raw_scroll{};
    std::vector<std::vector<std::string>> plugins;
    std::vector<DccChat> dcc_chats;
    std::vector<Mention> mentions;
    std::vector<IgnoreEntry> ignores;
    JoinDialogState join;
    JumpToState jump;
    std::string edit_which = "commands";
    EditListState edit;
    TextEventsState events;
    KeysState keys;
    BouncerWizardState wizard;
    BouncerWindowState bouncer;
    FileChooserState files;
    int list_sel = -1;           ///< the selected row of whichever list the scene shows
    float pane_at_press = 0;     ///< a pane drag: the size it started from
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
                           {"#cpp", "189", "C++ talk | no homework"},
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

    s.friends.friends = {{"alice", "Libera.Chat", true, "2 minutes ago"}, {"alice", "OFTC", true, "An hour ago"},
                         {"bob", "Libera.Chat", true, "5 minutes ago"}, {"dave", "ALL", false, "3 hours ago"},
                         {"heidi", "Libera.Chat", false, "Never"}};
    s.friends.selected = 0;
    s.urls = {"https://github.com/1ay1/ircpp", "https://soju.im", "https://libera.chat/guides/connect",
              "https://www.debian.org/support", "irc://irc.oftc.net/#debian", "https://example.org/cat.jpg"};
    s.raw = {{false, ":irc.libera.chat NOTICE * :*** Checking Ident"},
             {false, ":irc.libera.chat NOTICE * :*** Looking up your hostname..."},
             {true, "CAP LS 302"}, {true, "NICK ircpp"}, {true, "USER ircpp 0 * :ircpp"},
             {false, ":irc.libera.chat CAP * LS :account-notify away-notify chghost extended-join multi-prefix sasl server-time"},
             {true, "CAP REQ :account-notify away-notify chghost extended-join multi-prefix sasl server-time"},
             {true, "AUTHENTICATE PLAIN"}, {false, "AUTHENTICATE +"}, {true, "AUTHENTICATE ****"},
             {false, ":irc.libera.chat 903 ircpp :SASL authentication successful"}, {true, "CAP END"},
             {false, ":irc.libera.chat 001 ircpp :Welcome to the Libera.Chat Internet Relay Chat Network ircpp"},
             {true, "JOIN #ircpp"}, {false, ":ircpp!~ircpp@user/ircpp JOIN #ircpp * :ircpp"},
             {false, ":alice!~alice@user/alice PRIVMSG #ircpp :morning all"}, {true, "PRIVMSG #ircpp :o/"},
             {false, "PING :zirconium.libera.chat"}, {true, "PONG :zirconium.libera.chat"}};
    s.raw_scroll.offset.y = 1.0e9f;
    s.plugins = {{"Python", "2.0", "python.so", "Python scripting interface", "~/.config/ircpp/addons/python.so"},
                 {"Lua", "0.3", "lua.so", "Lua scripting interface", "~/.config/ircpp/addons/lua.so"},
                 {"FiSHLiM", "1.0.0", "fishlim.so", "FiSH encryption", "~/.config/ircpp/addons/fishlim.so"},
                 {"Sysinfo", "1.0", "sysinfo.so", "Display info about your hardware and OS", "~/.config/ircpp/addons/sysinfo.so"},
                 {"autoaway.py", "0.2", "autoaway.py", "Marks you away when idle", "~/.config/ircpp/addons/autoaway.py"}};
    s.dcc_chats = {{"Active", "alice", "2.1 KiB", "1.4 KiB", "Tue Oct 14 10:02:11"},
                   {"Waiting", "mallory", "0", "0", "Tue Oct 14 10:14:48", true}};
    s.mentions = {{"Tue 10:11", "Libera.Chat / #ircpp", "grace", "ircpp: the macOS build feels native now, thanks"},
                  {"Tue 09:41", "Libera.Chat / private", "alice", "ircpp, got a minute?"},
                  {"Mon 22:03", "OFTC / #debian", "bob", "ircpp: the bookworm image works"},
                  {"Mon 18:30", "Libera.Chat / #soju", "emersion", "ircpp: chathistory should work with that now"}};
    s.ignores = {{"*!*@198.51.100.*"}, {"spammer!*@*", true, true, false, false, false, false, false},
                 {"*!*@user/troll", true, true, true, true, true, true, false}};
    s.join.channel = "#cpp";
    s.jump.rows = {{"Libera.Chat", ""}, {"#cpp", "Libera.Chat"}, {"#linux", "Libera.Chat"}, {"#soju", "Libera.Chat"},
                   {"alice", "Libera.Chat"}, {"OFTC", ""}, {"#debian", "OFTC"}, {"#oftc", "OFTC"},
                   {"#a-really-long-channel-name-here", "OFTC"}};
    s.edit.rows = editlist_preset("commands").rows;
    s.edit.selected = 5;
    s.events.selected = static_cast<int>(ircpp::core::Ev::chan_message);
    for (ircpp::core::Ev ev : {ircpp::core::Ev::chan_message, ircpp::core::Ev::chan_action, ircpp::core::Ev::join, ircpp::core::Ev::change_nick}) {
        const int i = static_cast<int>(ev);
        const EventFormat& e = s.events.events[static_cast<std::size_t>(i)];
        s.events.preview.lines.push_back({"", format_event(e.format, sample_args(e))});
    }
    s.events.preview.scroll.offset.y = 1.0e9f;
    s.keys.selected = 1;
    for (const char* e : {"Add Notify", "Ban List", "Banned", "Beep", "Change Nick", "Channel Action", "Channel Action Hilight",
                          "Channel Message", "Channel Msg Hilight", "Channel Notice", "Connected", "Disconnected", "Invited",
                          "Join", "Kick", "Notice", "Part", "Private Message", "Private Message to Dialog", "Quit", "Topic Change"})
        s.prefs_win.sounds.events.push_back({e, ""});
    s.prefs_win.sounds.events[8].second = "beep.wav";
    s.prefs_win.sounds.events[18].second = "message.oga";
    s.prefs_win.sounds.selected = 8;
    s.bouncer.nets = {{"Libera.Chat", "irc.libera.chat", true, true, "online, in 4 channels"},
                      {"OFTC", "irc.oftc.net", true, false, "connecting"},
                      {"Rizon", "irc.rizon.net", false}};
    s.bouncer.channels = {{"#ircpp", false}, {"#cpp", false}, {"#linux", true}, {"#soju", false}};
    s.files.files = {{"addons", "", "Oct 12", true}, {"logs", "", "10:15", true}, {"scrollback", "", "10:15", true},
                     {"sounds", "", "Sep 30", true}, {"autoaway.py", "2.1 kB", "Oct 2"}, {"buttons.conf", "212 bytes", "Sep 30"},
                     {"commands.conf", "1.1 kB", "Sep 30"}, {"ircpp.conf", "6.8 kB", "10:02"}, {"servlist.conf", "31.4 kB", "Oct 13"},
                     {"urlhandlers.conf", "64 bytes", "Sep 30"}};
    s.files.selected = 4;
    s.files.filter = "Plugins and scripts";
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
struct PaneGrab { int i; };
struct PaneDrag { int i; float dx; };
struct ChatPress { float x, y; int count; };
struct ChatDrag { float x, y; };
struct OpenPopup { int kind; int i; Vec2 at; };   ///< 0 nick, 1 tab, 2 chat text, 3 input box
struct ClosePopup {};
struct PopupPick { int level; int i; };            ///< 0 the popup, 1 its submenu, 2 that one's
struct SubPick { int i; };                         ///< a main menu's submenu row
struct MenuKey { Key k; };
struct CaretMove { int how; bool shift; };         ///< -1 left, 1 right, -2 home, 2 end
struct SelectAll {};
struct DeleteFwd {};
struct ListPick { std::string list; int i; };
struct ScrollBy { std::uint64_t node; float dy; };
struct NotebookTab { std::string id; int i; };
struct WizardButton { int i; };                    ///< 0 back, 1 cancel, 2 next; 10+ the choose page's choices
struct ChartInsert { std::string ch; };
using Action = std::variant<SelectChan, ToggleExpand, OpenMenu, CloseMenu, MenuPick, SelectUser, TypeText, Backspace,
                            Send, ScrollChat, JumpBottom, PrefPage, SelectNetwork, PaneGrab, PaneDrag, ChatPress, ChatDrag,
                            OpenPopup, ClosePopup, PopupPick, SubPick, MenuKey, CaretMove, SelectAll, DeleteFwd, ListPick,
                            ScrollBy, NotebookTab, WizardButton, ChartInsert>;

template <class G>
inline int which(const G& g, std::string_view id, int n) {
    for (int i = 0; i < n; ++i)
        if (g.node == node_id(id, static_cast<std::size_t>(i))) return i;
    return -1;
}

/// The lists each window scene shows, by id, and how many rows they have.
inline std::vector<std::pair<std::string, int>> scene_lists(const State& s) {
    return {{"fr-list", static_cast<int>(s.friends.friends.size())}, {"ug-list", static_cast<int>(s.urls.size())},
            {"pl-list", static_cast<int>(s.plugins.size())}, {"dc-list", static_cast<int>(s.dcc_chats.size())},
            {"mn-list", static_cast<int>(s.mentions.size())}, {"ig-list", static_cast<int>(s.ignores.size())},
            {"el-list", static_cast<int>(s.edit.rows.size())}, {"te-list", static_cast<int>(s.events.events.size())},
            {"ks-list", static_cast<int>(s.keys.keys.size())}, {"snd-list", static_cast<int>(s.prefs_win.sounds.events.size())},
            {"fc-list", static_cast<int>(s.files.files.size())}, {"jt-list", static_cast<int>(jump_matches(s.jump).size())},
            {"cl-list", static_cast<int>(s.chanlist.channels.size())}};
}

/// A click. `pointer`: where it happened in the window (for menus).
inline std::optional<Action> route_click(const State& s, const Clicked& c, Vec2 pointer = {}) {
    const MainWindowState& w = s.win;
    if (c.button == MouseButton::right && s.scene.starts_with("main")) {
        if (int i = which(c, "ulist", static_cast<int>(w.sess.users.size())); i >= 0) return OpenPopup{0, i, pointer};
        if (int i = which(c, "tree-row", static_cast<int>(w.chans.size())); i >= 0) return OpenPopup{1, i, pointer};
        if (int i = which(c, "tab", static_cast<int>(w.chans.size())); i >= 0) return OpenPopup{1, i, pointer};
        if (c.node == node_id("chat")) return OpenPopup{2, 0, pointer};
        if (c.node == node_id("input") || c.node == node_id("topic")) return OpenPopup{3, 0, pointer};
    }
    if (w.popup_at) {
        if (int i = which(c, "popup", static_cast<int>(w.popup.size())); i >= 0) return PopupPick{0, i};
        if (int i = which(c, "popup-sub", 64); i >= 0) return PopupPick{1, i};
        if (int i = which(c, "popup-sub2", 64); i >= 0) return PopupPick{2, i};
        return ClosePopup{};
    }
    const auto menus = main_menu(w.menu);
    const int nmenus = static_cast<int>(menus.size());
    if (int i = which(c, "menubar", nmenus); i >= 0) return i == w.menu_open ? Action{CloseMenu{}} : Action{OpenMenu{i}};
    if (w.menu_open >= 0) {
        const auto& items = menus[static_cast<std::size_t>(w.menu_open)].items;
        if (int i = which(c, "menu", static_cast<int>(items.size())); i >= 0) return MenuPick{i};
        if (int i = which(c, "submenu", 64); i >= 0) return SubPick{i};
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
    for (const auto& [id, rows] : scene_lists(s))
        if (int i = which(c, id, rows); i >= 0) return ListPick{id, i};
    for (const char* tabs : {"ne-tab", "bn-tab"})
        if (int i = which(c, tabs, 4); i >= 0) return NotebookTab{tabs, i};
    if (int i = which(c, "bw-btn", 3); i >= 0) return WizardButton{i};
    if (int i = which(c, "bw-choice", 3); i >= 0) return WizardButton{10 + i};
    if (int i = which(c, "chart", 32 * 14); i >= 0) {
        const auto cps = ircpp::ui::detail::code_points(char_chart_rows()[static_cast<std::size_t>(i / 32)]);
        if (static_cast<std::size_t>(i % 32) < cps.size()) return ChartInsert{cps[static_cast<std::size_t>(i % 32)].first};
    }
    return std::nullopt;
}

inline std::optional<Action> route_press(const State& s, const Pressed& p) {
    if (p.button != MouseButton::left) return std::nullopt;
    if (int i = which(p, "pane", 2); i >= 0) return PaneGrab{i};
    if (p.node == node_id("chat"))
        return ChatPress{p.local.x, p.local.y + std::clamp(s.win.sess.chat.scroll.offset.y, 0.0f, s.win.sess.chat.scroll.max_offset.y), p.count};
    return std::nullopt;
}

inline std::optional<Action> route_drag(const State& s, const Dragged& d) {
    if (int i = which(d, "pane", 2); i >= 0) return PaneDrag{i, d.travel.x()};
    if (d.node == node_id("chat"))
        return ChatDrag{d.local.x, d.local.y + std::clamp(s.win.sess.chat.scroll.offset.y, 0.0f, s.win.sess.chat.scroll.max_offset.y)};
    return std::nullopt;
}

inline std::optional<Action> route_scroll(const State&, const Scrolled& sc) {
    if (sc.node == node_id("chat")) return ScrollChat{sc.delta.y};
    return ScrollBy{sc.node, sc.delta.y};
}

inline std::optional<Action> route_key(const State& s, const KeyEvent& k) {
    const MainWindowState& w = s.win;
    const bool cmd = k.mods.ctrl || k.mods.super;
    if (k.key == Key::escape && w.popup_at) return ClosePopup{};
    if (k.key == Key::escape && w.menu_open >= 0) return CloseMenu{};
    if ((w.menu_open >= 0 || w.popup_at) &&
        (k.key == Key::up || k.key == Key::down || k.key == Key::left || k.key == Key::right || k.key == Key::enter))
        return MenuKey{k.key};
    if (k.key == Key::f10 && w.menu_open < 0) return MenuKey{k.key};
    if (s.scene == "jump-to" && (k.key == Key::up || k.key == Key::down))
        return ListPick{"jt-list", s.jump.selected + (k.key == Key::up ? -1 : 1)};
    if (k.key == Key::backspace) return Backspace{};
    if (k.key == Key::del) return DeleteFwd{};
    if (k.key == Key::enter) return Send{};
    if (k.key == Key::left) return CaretMove{-1, k.mods.shift};
    if (k.key == Key::right) return CaretMove{1, k.mods.shift};
    if (k.key == Key::home) return CaretMove{-2, k.mods.shift};
    if (k.key == Key::end) return CaretMove{2, k.mods.shift};
    if (cmd && k.key == Key::a) return SelectAll{};
    if (k.key == Key::page_up) return ScrollChat{300};
    if (k.key == Key::page_down) return ScrollChat{-300};
    return std::nullopt;
}

inline std::optional<Action> route_text(const State&, const TextEvent& t) {
    if (t.text.empty()) return std::nullopt;
    return TypeText{std::string{t.text}};
}

// ── editing the input box ────────────────────────────────────────────────

/// A stand-in spell checker: a few words everyone misspells.
inline std::vector<std::pair<int, int>> spell_ranges(std::string_view t) {
    static const char* bad[] = {"teh", "recieve", "seperate", "definately", "wierd", "occured", "untill", "thier"};
    std::vector<std::pair<int, int>> out;
    std::size_t i = 0;
    while (i < t.size()) {
        while (i < t.size() && !std::isalpha(static_cast<unsigned char>(t[i]))) ++i;
        std::size_t j = i;
        while (j < t.size() && std::isalpha(static_cast<unsigned char>(t[j]))) ++j;
        const std::string_view w = t.substr(i, j - i);
        for (const char* b : bad)
            if (w == b) out.push_back({static_cast<int>(i), static_cast<int>(j)});
        i = j;
    }
    return out;
}

using ircpp::ui::edit::cut_selection;
using ircpp::ui::edit::next_char;
using ircpp::ui::edit::prev_char;
using ircpp::ui::edit::set_caret;

inline void after_edit(SessionView& sv) {
    const std::string& t = sv.input.text;
    sv.cmd_open = !t.empty() && t[0] == '/' && t.find(' ') == std::string::npos;
    sv.input.misspelled = spell_ranges(t);
}

// ── keyboard in menus ────────────────────────────────────────────────────

using ircpp::ui::nav::close_popup;
inline int menu_step(const std::vector<MenuEntry>& items, int from, int dir) { return ircpp::ui::nav::step(items, from, dir); }

/// A main-menu choice that lives in a submenu (Channel Switcher, Network Meters).
inline void pick_sub(MainWindowState& w, const MenuEntry& e) {
    const std::string l = mnemonic_strip(e.label);
    if (l == "Tabs") w.menu.tree = false;
    else if (l == "Tree") w.menu.tree = true;
    else if (l == "Off") w.menu.meters = 0;
    else if (l == "Graph") w.menu.meters = 1;
    else if (l == "Text") w.menu.meters = 2;
    else if (l == "Both") w.menu.meters = 3;
    w.menu_open = -1; w.sub_open = -1; w.menu_sub_hover = -1;
}

inline void menu_key(State& s, Key k) {
    MainWindowState& w = s.win;
    if (w.popup_at) {
        auto& items = w.popup;
        const bool in_sub = w.popup_sub >= 0 && w.popup_sub_hover >= 0;
        const auto* sub = w.popup_sub >= 0 ? &items[static_cast<std::size_t>(w.popup_sub)].sub : nullptr;
        if (k == Key::down || k == Key::up) {
            const int d = k == Key::down ? 1 : -1;
            if (in_sub) w.popup_sub_hover = menu_step(*sub, w.popup_sub_hover, d);
            else { w.popup_hover = menu_step(items, w.popup_hover, d); w.popup_sub = -1; }
        } else if (k == Key::right) {
            if (!in_sub && w.popup_hover >= 0 && items[static_cast<std::size_t>(w.popup_hover)].kind == MenuEntry::submenu) {
                w.popup_sub = w.popup_hover;
                w.popup_sub_hover = menu_step(items[static_cast<std::size_t>(w.popup_sub)].sub, -1, 1);
            } else if (in_sub && (*sub)[static_cast<std::size_t>(w.popup_sub_hover)].kind == MenuEntry::submenu) {
                w.popup_sub2 = w.popup_sub_hover;
            }
        } else if (k == Key::left) {
            if (w.popup_sub2 >= 0) w.popup_sub2 = -1;
            else if (in_sub) { w.popup_sub = -1; w.popup_sub_hover = -1; }
        } else if (k == Key::enter) {
            close_popup(w);
        }
        return;
    }
    const auto menus = main_menu(w.menu);
    const int n = static_cast<int>(menus.size());
    if (k == Key::f10) { w.menu_open = 0; w.menu_hover = menu_step(menus[0].items, -1, 1); return; }
    if (w.menu_open < 0 || w.menu_open >= n) return;
    const auto& items = menus[static_cast<std::size_t>(w.menu_open)].items;
    const bool in_sub = w.sub_open >= 0 && w.menu_sub_hover >= 0;
    if (k == Key::down || k == Key::up) {
        const int d = k == Key::down ? 1 : -1;
        if (in_sub) w.menu_sub_hover = menu_step(items[static_cast<std::size_t>(w.sub_open)].sub, w.menu_sub_hover, d);
        else { w.menu_hover = menu_step(items, w.menu_hover, d); w.sub_open = -1; }
    } else if (k == Key::right) {
        if (!in_sub && w.menu_hover >= 0 && items[static_cast<std::size_t>(w.menu_hover)].kind == MenuEntry::submenu) {
            w.sub_open = w.menu_hover;
            w.menu_sub_hover = menu_step(items[static_cast<std::size_t>(w.sub_open)].sub, -1, 1);
        } else {
            w.menu_open = (w.menu_open + 1) % n; w.sub_open = -1; w.menu_sub_hover = -1;
            w.menu_hover = menu_step(menus[static_cast<std::size_t>(w.menu_open)].items, -1, 1);
        }
    } else if (k == Key::left) {
        if (in_sub) { w.sub_open = -1; w.menu_sub_hover = -1; }
        else {
            w.menu_open = (w.menu_open + n - 1) % n; w.sub_open = -1;
            w.menu_hover = menu_step(menus[static_cast<std::size_t>(w.menu_open)].items, -1, 1);
        }
    } else if (k == Key::enter) {
        if (in_sub) pick_sub(w, items[static_cast<std::size_t>(w.sub_open)].sub[static_cast<std::size_t>(w.menu_sub_hover)]);
        else if (w.menu_hover >= 0) {
            if (items[static_cast<std::size_t>(w.menu_hover)].kind == MenuEntry::submenu) {
                w.sub_open = w.menu_hover;
                w.menu_sub_hover = menu_step(items[static_cast<std::size_t>(w.sub_open)].sub, -1, 1);
            } else { w.menu_open = -1; w.sub_open = -1; }
        }
    }
}

/// The scroll state a scrolled node belongs to: a list's area or any row of it.
inline ScrollState* scroll_of(State& s, std::uint64_t node) {
    const auto in = [&](std::string_view id, int n) {
        if (node == node_id(std::string{id} + "-area")) return true;
        for (int i = 0; i < n; ++i) if (node == node_id(id, static_cast<std::size_t>(i))) return true;
        return false;
    };
    if (in("ulist", static_cast<int>(s.win.sess.users.size()))) return &s.win.sess.user_scroll;
    if (in("nl-net", static_cast<int>(s.netlist.networks.size()))) return &s.netlist.scroll;
    if (in("cl-list", static_cast<int>(s.chanlist.channels.size()))) return &s.chanlist.scroll;
    if (in("ug-list", static_cast<int>(s.urls.size()))) return &s.url_scroll;
    if (node == node_id("raw")) return &s.raw_scroll;
    if (in("el-list", static_cast<int>(s.edit.rows.size()))) return &s.edit.scroll;
    if (in("te-list", static_cast<int>(s.events.events.size()))) return &s.events.scroll;
    if (node == node_id("te-preview")) return &s.events.preview.scroll;
    if (in("ks-list", static_cast<int>(s.keys.keys.size()))) return &s.keys.scroll;
    if (in("snd-list", static_cast<int>(s.prefs_win.sounds.events.size()))) return &s.prefs_win.sounds.scroll;
    if (in("fc-list", static_cast<int>(s.files.files.size()))) return &s.files.scroll;
    return nullptr;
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
            if (s.scene == "jump-to") { s.jump.query += x.s; s.jump.selected = 0; return; }
            InputState& in = w.sess.input;
            cut_selection(in);
            const int at = in.caret_at();
            in.text.insert(static_cast<std::size_t>(at), x.s);
            set_caret(in, at + static_cast<int>(x.s.size()));
            after_edit(w.sess);
        } else if constexpr (std::is_same_v<T, Backspace>) {
            if (s.scene == "jump-to") {
                auto& q = s.jump.query;
                q.erase(static_cast<std::size_t>(prev_char(q, static_cast<int>(q.size()))));
                return;
            }
            InputState& in = w.sess.input;
            if (!cut_selection(in)) {
                const int at = in.caret_at(), from = prev_char(in.text, at);
                in.text.erase(static_cast<std::size_t>(from), static_cast<std::size_t>(at - from));
                set_caret(in, from);
            }
            after_edit(w.sess);
        } else if constexpr (std::is_same_v<T, DeleteFwd>) {
            InputState& in = w.sess.input;
            if (!cut_selection(in)) {
                const int at = in.caret_at(), to = next_char(in.text, at);
                in.text.erase(static_cast<std::size_t>(at), static_cast<std::size_t>(to - at));
                set_caret(in, at);
            }
            after_edit(w.sess);
        } else if constexpr (std::is_same_v<T, CaretMove>) {
            InputState& in = w.sess.input;
            const int at = in.caret_at();
            if (!x.shift && in.has_selection() && (x.how == -1 || x.how == 1)) {
                // an arrow collapses a selection to its edge
                const int a = std::min(in.sel_anchor, at), b = std::max(in.sel_anchor, at);
                in.sel_anchor = -1;
                set_caret(in, x.how < 0 ? a : b);
                return;
            }
            if (x.shift && in.sel_anchor < 0) in.sel_anchor = at;
            if (!x.shift) in.sel_anchor = -1;
            const int to = x.how == -1 ? prev_char(in.text, at) : x.how == 1 ? next_char(in.text, at)
                         : x.how == -2 ? 0 : static_cast<int>(in.text.size());
            set_caret(in, to);
            if (in.sel_anchor == in.caret_at()) in.sel_anchor = -1;
        } else if constexpr (std::is_same_v<T, SelectAll>) {
            InputState& in = w.sess.input;
            if (in.text.empty()) return;
            in.sel_anchor = 0;
            in.caret = -1;
        } else if constexpr (std::is_same_v<T, Send>) {
            if (w.sess.input.text.empty()) return;
            w.sess.chat.lines.push_back({"10:16 ", mine(w.sess.input.nick, w.sess.input.text)});
            w.sess.input.text.clear();
            w.sess.input.caret = -1;
            w.sess.input.sel_anchor = -1;
            w.sess.input.misspelled.clear();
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
        } else if constexpr (std::is_same_v<T, PaneGrab>) {
            s.pane_at_press = x.i == 0 ? s.prefs.pane_left : s.prefs.pane_right;
        } else if constexpr (std::is_same_v<T, PaneDrag>) {
            // GtkPaned: the panes keep a minimum, the chat keeps at least 120px
            if (x.i == 0) s.prefs.pane_left = std::clamp(s.pane_at_press + x.dx, 60.0f, 600.0f);
            else s.prefs.pane_right = std::clamp(s.pane_at_press - x.dx, 80.0f, 600.0f);
        } else if constexpr (std::is_same_v<T, ChatPress>) {
            chat_select::press(w.sess.chat, x.x, x.y, x.count);
        } else if constexpr (std::is_same_v<T, ChatDrag>) {
            chat_select::drag(w.sess.chat, x.x, x.y);
        } else if constexpr (std::is_same_v<T, OpenPopup>) {
            close_popup(w);
            w.menu_open = -1;
            if (x.kind == 0) {
                w.sess.user_sel = {x.i};
                const User& usr = w.sess.users[static_cast<std::size_t>(x.i)];
                w.popup = nick_menu(usr.nick, usr.host);
            } else if (x.kind == 1) {
                const ChanItem& c = w.chans[static_cast<std::size_t>(x.i)];
                w.popup = tab_menu(c.name, c.kind == ChanKind::server ? TabKind::server
                                           : c.kind == ChanKind::dialog ? TabKind::dialog : TabKind::channel,
                                   {.autojoin = c.name == "#ircpp"});
            } else if (x.kind == 2) {
                w.popup = text_menu(w.menu, w.sess.chat.sel_end >= 0);
            } else {
                const InputState& in = w.sess.input;
                std::string word;
                if (!in.misspelled.empty())
                    word = in.text.substr(static_cast<std::size_t>(in.misspelled[0].first),
                                          static_cast<std::size_t>(in.misspelled[0].second - in.misspelled[0].first));
                w.popup = input_menu(in.has_selection(), word, word.empty() ? std::vector<std::string>{}
                                                                          : std::vector<std::string>{"the", "tech", "ten", "tea", "eh"});
            }
            w.popup_at = x.at;
        } else if constexpr (std::is_same_v<T, ClosePopup>) {
            close_popup(w);
        } else if constexpr (std::is_same_v<T, PopupPick>) {
            if (x.level == 0) {
                const MenuEntry& e = w.popup[static_cast<std::size_t>(x.i)];
                if (e.kind == MenuEntry::submenu) { w.popup_sub = x.i; w.popup_sub_hover = -1; w.popup_sub2 = -1; return; }
            } else if (x.level == 1 && w.popup_sub >= 0) {
                const MenuEntry& e = w.popup[static_cast<std::size_t>(w.popup_sub)].sub[static_cast<std::size_t>(x.i)];
                if (e.kind == MenuEntry::submenu) { w.popup_sub_hover = x.i; w.popup_sub2 = x.i; return; }
            }
            close_popup(w);
        } else if constexpr (std::is_same_v<T, SubPick>) {
            const auto menus = main_menu(w.menu);
            if (w.menu_open < 0 || w.sub_open < 0) return;
            const auto& sub = menus[static_cast<std::size_t>(w.menu_open)].items[static_cast<std::size_t>(w.sub_open)].sub;
            if (x.i < static_cast<int>(sub.size())) pick_sub(w, sub[static_cast<std::size_t>(x.i)]);
        } else if constexpr (std::is_same_v<T, MenuKey>) {
            menu_key(s, x.k);
        } else if constexpr (std::is_same_v<T, ListPick>) {
            s.list_sel = x.i;
            if (x.list == "fr-list") s.friends.selected = x.i;
            else if (x.list == "ug-list") s.url_sel = x.i;
            else if (x.list == "el-list") { s.edit.selected = x.i; s.edit.edit_col = -1; }
            else if (x.list == "te-list") s.events.selected = x.i;
            else if (x.list == "ks-list") s.keys.selected = x.i;
            else if (x.list == "snd-list") s.prefs_win.sounds.selected = x.i;
            else if (x.list == "fc-list") s.files.selected = x.i;
            else if (x.list == "cl-list") s.chanlist.selected = x.i;
            else if (x.list == "jt-list")
                s.jump.selected = std::clamp(x.i, 0, std::max(static_cast<int>(jump_matches(s.jump).size()) - 1, 0));
        } else if constexpr (std::is_same_v<T, ScrollBy>) {
            if (ScrollState* sc = scroll_of(s, x.node)) sc->scroll_by({0, x.dy});
        } else if constexpr (std::is_same_v<T, NotebookTab>) {
            if (x.id == "ne-tab") s.netedit.tab = std::min(x.i, 2);
            else s.bouncer.tab = x.i;
        } else if constexpr (std::is_same_v<T, WizardButton>) {
            using W = BouncerWizardState;
            auto& z = s.wizard;
            if (x.i >= 10) z.page = x.i == 10 ? W::bouncer : x.i == 11 ? W::persist : W::explain;
            else if (x.i == 0) z.page = z.page == W::networks ? W::bouncer : W::choose;
            else if (x.i == 1) z.page = W::choose;
            else if (z.page == W::bouncer) z.page = W::networks;
        } else if constexpr (std::is_same_v<T, ChartInsert>) {
            w.sess.input.text += x.ch;
        }
    }, a);
}

// ── scenes ──────────────────────────────────────────────────────────────

struct Scene { const char* name; Vec2 size; const char* what; };

inline const std::vector<Scene>& scenes() {
    static const std::vector<Scene> v{
        {"main", {960, 600}, "the main window: tree, chat, user list"},
        {"main-tabs", {960, 600}, "tabs at the bottom instead of the tree"},
        {"main-tabs-top", {960, 600}, "tabs across the top, the user list on the left"},
        {"main-tabs-side", {960, 600}, "tabs down the right, the user list on the left"},
        {"main-compact", {640, 400}, "the default 640x400 window, default pane sizes"},
        {"menu", {960, 600}, "View menu open, Channel Switcher submenu"},
        {"nick-menu", {960, 600}, "right-click on a nick"},
        {"cmd-popup", {960, 600}, "typing / in the input box"},
        {"bars", {960, 600}, "mode buttons, search bar, reply bar, typing, user list buttons, text meters"},
        {"scrolled", {960, 600}, "scrolled up: the jump-to-latest box"},
        {"controls", {720, 520}, "every control and its states"},
        {"network-list", window_size("network-list"), "Network List"},
        {"network-edit", window_size("network-edit"), "Edit Network"},
        {"preferences", {780, 560}, "Settings: Appearance"},
        {"prefs-chat", {780, 560}, "Settings: Chat"},
        {"prefs-alerts", {780, 560}, "Settings: Notifications"},
        {"prefs-automation", {780, 600}, "Settings: Automation"},
        {"prefs-logging", {780, 560}, "Settings: Logging"},
        {"prefs-commands", {780, 560}, "Settings: Your Commands"},
        {"prefs-dropdown", {780, 560}, "Settings: the Theme dropdown open"},
        {"channel-list", {640, 480}, "Channel List"},
        {"ban-list", {700, 300}, "Ban List"},
        {"file-transfers", {760, 280}, "Uploads and Downloads"},
        {"ignore-list", {700, 300}, "Ignore list, with its stats"},
        {"about", {380, 400}, "About ircpp"},
        {"about-credits", {380, 400}, "About ircpp: Credits"},
        {"about-license", {380, 400}, "About ircpp: License"},
        {"stay-online", {540, 620}, "Stay online: the choices, your bouncers"},
        {"stay-online-login", {540, 620}, "Stay online: your bouncer, checked"},
        {"stay-online-networks", {540, 620}, "Stay online: which networks"},
        {"stay-online-ergo", {540, 620}, "Stay online: keep me online on my network"},
        {"message", {420, 160}, "a message dialog"},
        {"confirm", {420, 150}, "a confirm dialog (destructive)"},
        {"main-sidetabs", {960, 600}, "tabs down the left side"},
        {"main-hosts", {960, 600}, "the user list with hostnames"},
        {"input-edit", {960, 600}, "a drag selection in the chat; selection, caret and spelling in the input box"},
        {"url-menu", {960, 600}, "right-click on a link"},
        {"chan-menu", {960, 600}, "right-click on a #channel in the text"},
        {"tab-menu", {960, 600}, "right-click on a tree row: Settings open"},
        {"input-menu", {960, 600}, "right-click in the input box on a misspelled word"},
        {"input-colors", {960, 600}, "Insert Attribute or Color Code > Colors 0-7"},
        {"text-menu", {960, 600}, "right-click on plain chat text"},
        {"usermenu", {960, 600}, "the Usermenu (gui_usermenu on)"},
        {"nick-kickban", {960, 600}, "the nick menu, two submenus deep"},
        {"tray-menu", {960, 600}, "the tray icon's menu"},
        {"tooltip", {960, 600}, "a mode button's tooltip"},
        {"url-preview", {960, 600}, "the image a link points at"},
        {"notification", {960, 600}, "a desktop notification for a highlight"},
        {"friends", {400, 250}, "Friends List"},
        {"friend-add", {440, 160}, "Friends List: Add"},
        {"url-grabber", {400, 256}, "URL Grabber"},
        {"raw-log", {640, 320}, "Raw Log"},
        {"plugins", {700, 300}, "Plugins and Scripts"},
        {"dcc-chat", {550, 180}, "DCC Chat List"},
        {"mentions", {640, 320}, "Mentions"},
        {"ignore-add", {420, 110}, "Ignore list: Add (a one-line prompt)"},
        {"ignore-clear", {420, 150}, "Ignore list: Clear"},
        {"join-dialog", {470, 400}, "Connection Complete: join a channel"},
        {"jump-to", {360, 320}, "Jump To, filtering"},
        {"char-chart", {520, 400}, "Character Chart"},
        {"text-events", {600, 455}, "Edit Events"},
        {"keys", {600, 360}, "Keyboard Shortcuts"},
        {"edit-commands", {450, 250}, "User Defined Commands"},
        {"edit-popup", {450, 250}, "Userlist Popup menu, a cell being edited"},
        {"edit-replace", {450, 250}, "Replace"},
        {"edit-ctcpreply", {450, 250}, "CTCP Replies"},
        {"edit-urlhandlers", {450, 250}, "URL Handlers"},
        {"edit-buttons", {450, 250}, "Userlist buttons"},
        {"edit-dlgbuttons", {450, 250}, "Dialog buttons"},
        {"edit-usermenu", {450, 250}, "User menu"},
        {"edit-help", {450, 420}, "User Defined Commands, its help tooltip"},
        {"bouncer-wizard", {560, 420}, "Stay online: choose"},
        {"bouncer-login", {560, 340}, "Stay online: your bouncer"},
        {"bouncer-networks", {560, 470}, "Stay online: which networks"},
        {"bouncer-persist", {560, 300}, "Stay online: keep me online on my network"},
        {"bouncer-explain", {560, 380}, "Stay online: what's a bouncer?"},
        {"bouncer", {560, 420}, "Bouncer: networks"},
        {"bouncer-channels", {560, 420}, "Bouncer: channels"},
        {"bouncer-access", {560, 520}, "Bouncer: access"},
        {"bouncer-add", {420, 260}, "Add a network to the bouncer"},
        {"yes-no", {420, 110}, "a yes/no prompt"},
        {"get-int", {420, 110}, "a number prompt"},
        {"file-open", {760, 480}, "the file chooser: open"},
        {"file-save", {760, 480}, "the file chooser: save"},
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
    st.scene = std::string{name};
    MainWindowState& w = st.win;
    if (name == "main-compact") { st.prefs.pane_left = 128; st.prefs.pane_right = 100; }
    if (name == "main-tabs") { w.menu.tree = false; st.prefs.tab_pos = 6; }
    if (name == "main-tabs-top") { w.menu.tree = false; st.prefs.tab_pos = 5; st.prefs.ulist_pos = 1; }
    if (name == "main-tabs-side") { w.menu.tree = false; st.prefs.tab_pos = 3; st.prefs.ulist_pos = 1; }
    if (name == "menu") { w.menu_open = 1; w.menu_hover = 5; w.sub_open = 5; }
    if (name == "nick-menu") {
        w.popup = nick_menu("alice");
        w.popup_at = Vec2{size.x - 250, 140};
        w.popup_hover = 7; w.popup_sub = 7;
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
    if (name == "prefs-chat") st.prefs_win.page = "Chat";
    if (name == "prefs-alerts") st.prefs_win.page = "Notifications";
    if (name == "prefs-automation") st.prefs_win.page = "Automation";
    if (name == "prefs-logging") st.prefs_win.page = "Logging";
    if (name == "prefs-commands") st.prefs_win.page = "Your Commands";
    st.prefs_win.fonts = {"SF Mono", "Menlo", "Monaco", "JetBrains Mono", "Fira Code", "Courier New"};
    st.prefs_win.live = {{"Font", "SF Mono"}};
    if (name == "prefs-dropdown") {
        st.prefs_win.open = 1;
        st.prefs_win.hover = 3;
        st.prefs_win.open_at = {196 + 26 + 410, 22 + 34 + 46 + 8};
    }
    if (name == "main-sidetabs") { w.menu.tree = false; st.prefs.tab_pos = 1; }
    if (name == "main-hosts") { st.prefs.ulist_hosts = true; st.prefs.pane_right = 330; }
    if (name == "input-edit") {
        w.sess.input.text = "I definately recieve teh logs now";
        w.sess.input.sel_anchor = 13;
        w.sess.input.caret = 20;
        w.sess.input.misspelled = spell_ranges(w.sess.input.text);
        w.sess.chat.sel_anchor = 4;
        w.sess.chat.sel_end = 6;
        w.sess.chat.sel_anchor_col = 3;    // from "ning all" to "carol"
        w.sess.chat.sel_end_col = 5;
    }
    const auto popup = [&](std::vector<MenuEntry> m, Vec2 at, int hover = -1, int sub = -1, int sub_hover = -1, int sub2 = -1) {
        w.popup = std::move(m);
        w.popup_at = at;
        w.popup_hover = hover; w.popup_sub = sub; w.popup_sub_hover = sub_hover; w.popup_sub2 = sub2;
    };
    if (name == "url-menu") { popup(url_menu("https://github.com/1ay1/ircpp"), {420, 96}, 2); w.sess.chat.hover_url_line = 2; }
    if (name == "chan-menu") popup(chan_menu("#ircpp", true, true, true), {330, 96}, 3);
    if (name == "tab-menu") popup(tab_menu("#cpp", TabKind::channel, {.autojoin = true}), {70, 70}, 3, 3);
    if (name == "input-menu" || name == "input-colors") {
        w.sess.input.text = "teh logs are in";
        w.sess.input.misspelled = spell_ranges(w.sess.input.text);
        auto m = input_menu(false, "teh", {"the", "tech", "ten", "tea", "eh"});
        if (name == "input-menu") popup(std::move(m), {200, size.y - 330}, 0, 0);
        else popup(std::move(m), {200, size.y - 330}, 10, 10, 5, 5);
    }
    if (name == "text-menu") { popup(text_menu(w.menu, true), {360, 200}, 9, 9); w.sess.chat.sel_anchor = 9; w.sess.chat.sel_end = 9; }
    if (name == "usermenu") { w.menu.usermenu = true; w.menu_open = 3; w.menu_hover = 1; }
    if (name == "nick-kickban") {
        popup(nick_menu("mallory", "~mal@198.51.100.4"), Vec2{size.x - 420, 120}, 7, 7, 6, 6);
        for (std::size_t i = 0; i < w.sess.users.size(); ++i)
            if (w.sess.users[i].nick == "mallory") w.sess.user_sel = {static_cast<int>(i)};
    }
    if (name == "tray-menu") popup(tray_menu(false), {size.x - 230, 4}, 2, 2);
    if (name == "tooltip") {
        w.menu.mode_buttons = true;
        w.tooltip = std::pair<std::string, Vec2>{"Topic Protection", Vec2{size.x - 330, 40}};
    }
    if (name == "url-preview") {
        w.sess.chat.lines.push_back({"10:16 ", msg("frank", "the new icon: https://example.org/cat.jpg")});
        w.sess.chat.hover_url_line = static_cast<int>(w.sess.chat.lines.size()) - 1;
        w.preview_at = Vec2{520, size.y - 70};
    }
    if (name == "friends") st.friends.selected = 2;
    if (name.starts_with("edit-")) {
        st.edit_which = name == "edit-help" ? "commands" : std::string{name.substr(5)};
        st.edit.rows = editlist_preset(st.edit_which).rows;
        st.edit.selected = std::min(1, static_cast<int>(st.edit.rows.size()) - 1);
        if (name == "edit-popup") { st.edit.selected = 3; st.edit.edit_col = 0; st.edit.edit_text = "_Add to Friends List\u2026~gtk-add~"; }
    }
    if (name == "jump-to") { st.jump.query = "de"; st.jump.selected = 0; }
    using W = BouncerWizardState;
    if (name == "bouncer-login") {
        st.wizard.page = W::bouncer;
        st.wizard.address = "bnc.example.org:6697";
        st.wizard.user = "ayush";
        st.wizard.password = "hunter2";
        st.wizard.check = W::ok;
        st.wizard.check_text = "soju 0.8 answers at bnc.example.org:6697 (encrypted), and the login works";
    }
    if (name == "bouncer-networks") st.wizard.page = W::networks;
    if (name == "bouncer-persist") {
        st.wizard.page = W::persist;
        st.wizard.account = "ayush";
        st.wizard.status = "\u2713 Libera.Chat can keep you online (it runs Ergo's always-on)";
    }
    if (name == "bouncer-explain") st.wizard.page = W::explain;
    if (name == "bouncer-wizard") { st.wizard.looking = false; st.wizard.detected = {"soju on this computer"}; }
    if (name == "bouncer-channels") st.bouncer.tab = 1;
    if (name == "bouncer-access") st.bouncer.tab = 2;
    if (name == "file-save") {
        st.files.save = true;
        st.files.title = "Save As...";
        st.files.name = "rawlog-libera.txt";
        st.files.filter.clear();
        st.files.selected = -1;
    }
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
    if (name == "ignore-list") return ignore_list(u, st.ignores, 0, {12, 4, 1, 3, 0});
    if (name == "about") return about(u);
    if (name == "about-credits") return about(u, 1);
    if (name.starts_with("stay-online")) {
        StayOnline so;
        so.mine = {{"bnc.example.org:6697", {"Libera.Chat (bouncer)", "OFTC (bouncer)"}, 2, false}};
        so.host = "bnc.example.org";
        so.user = "ayush";
        so.password = "hunter2";
        so.kind = "soju";
        if (name == "stay-online-login") {
            so.step = 1;
            so.status = BncStatus::ok;
            so.status_text = "That's soju, and the password is right. It's on 1 network: Libera.Chat.";
            so.can_next = true;
        }
        if (name == "stay-online-networks") {
            so.step = 2;
            so.nets = {{"Libera.Chat", "", true, true}, {"OFTC", "irc.oftc.net", false, true}, {"EFnet", "irc.efnet.org", false, false},
                       {"IRCnet", "open.ircnet.net", false, false}, {"Rizon", "irc.rizon.net", false, false}};
        }
        if (name == "stay-online-ergo") {
            so.step = 3;
            so.pnets = {"Libera.Chat", "Ergo", "OFTC"};
            so.pnet = 1;
            so.account = "ayush";
            so.pstatus = BncStatus::ok;
            so.pstatus_text = "This network can keep you online. Give your account on it and Connect.";
        }
        std::array<EntryOpts, 7> e{};
        return stay_online(u, so, e);
    }
    if (name == "about-license") { static ScrollState sc; return about(u, 2, &sc); }
    if (name == "message")
        return message_dialog(u, "msg", "Unknown command. Try /help.", {{"_OK", true}});
    if (name == "confirm")
        return message_dialog(u, "msg", "Really remove network \"Libera.Chat\" and all its servers?",
                              {{"_Cancel", true}, {"_Remove", false, true}});
    if (name == "friends") return friends_list(u, st.friends);
    if (name == "friend-add") return friend_add_dialog(u, "carol");
    if (name == "url-grabber") return url_grabber(u, st.urls, st.url_sel, &st.url_scroll);
    if (name == "raw-log") return raw_log(u, st.raw, st.raw_scroll);
    if (name == "plugins") return plugins_window(u, st.plugins, 0);
    if (name == "dcc-chat") return dcc_chat_list(u, st.dcc_chats, {1});
    if (name == "mentions") return mentions_window(u, st.mentions, 0);
    if (name == "ignore-add") return get_str_dialog(u, "ia", "Enter mask to ignore:", "nick!userid@host.com");
    if (name == "ignore-clear")
        return message_dialog(u, "msg", "Are you sure you want to remove all ignores?", {{"_Cancel", true}, {"_Remove All", false, true}});
    if (name == "join-dialog") return join_dialog(u, st.join);
    if (name == "jump-to") return jump_to(u, st.jump);
    if (name == "char-chart") return char_chart(u);
    if (name == "text-events") return text_events(u, st.events);
    if (name == "keys") return keyboard_shortcuts(u, st.keys);
    if (name.starts_with("edit-")) {
        const EditListPreset p = editlist_preset(st.edit_which);
        Node ed = edit_list(u, p, st.edit);
        if (name != "edit-help") return ed;
        // the help is the list's tooltip
        return (z(node(std::move(ed)) | fill_both(), node(tooltip(u, p.help)) | absolute(120, 70)) | fill_both()).build();
    }
    if (name.starts_with("bouncer-wizard") || name == "bouncer-login" || name == "bouncer-networks" || name == "bouncer-persist" ||
        name == "bouncer-explain")
        return bouncer_wizard(u, st.wizard);
    if (name == "bouncer" || name == "bouncer-channels" || name == "bouncer-access") return bouncer_window(u, st.bouncer);
    if (name == "bouncer-add") return bouncer_add_network(u, "work", "irc.example.org");
    if (name == "yes-no") return yes_no_dialog(u, "yn", "Do you want to keep the old settings?");
    if (name == "get-int") return get_int_dialog(u, "gi", "Enter limit:", 50);
    if (name.starts_with("file-")) return file_chooser(u, st.files);
    if (name == "notification")
        return (z(node(main_window(u, st.win)) | fill_both(),
                  node(notification(u, notification_title("hilight", "grace", "#ircpp"),
                                    "ircpp: the macOS build feels native now, thanks")) | absolute(u.c.size.x - 376, 34))
                | fill_both()).build();
    return main_window(u, st.win);
}

}  // namespace demo_state
