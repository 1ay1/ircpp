#pragma once
// ircpp/editors.hpp — the Settings menu's editors
//
//   edit_list           the shared two-column editor (editlist.c), 450x250:
//                       Auto Replace, CTCP Replies, Dialog Buttons, URL
//                       Handlers, User Commands, User List Buttons, User List
//                       Popup, the Usermenu. editlist_preset() has each
//                       one's title, columns, help and default contents.
//   text_events         "Edit Events", 600x455: events and their formats,
//                       the $-argument help, a live preview
//   keyboard_shortcuts  "Keyboard Shortcuts - ircpp", 600x360
//   sounds_page         Preferences > Sounds

#include "dialog.hpp"
#include "listview.hpp"
#include "xtext.hpp"

#include <string>
#include <vector>

namespace ircpp {

// ── the shared list editor ──────────────────────────────────────────────

struct EditListPreset {
    std::string title;            ///< the window title
    std::string col1 = "Name", col2 = "Command";
    std::string help;             ///< the list's tooltip ("Special codes")
    std::vector<std::vector<std::string>> rows;
};

namespace detail {
inline const char* ulbutton_codes =
    "%a  =  all selected nicks\n%c  =  current channel\n%e  =  current network name\n%h  =  selected nick's hostname\n"
    "%m  =  machine info\n%n  =  your nick\n%s  =  selected nick\n%t  =  time/date\n%u  =  selected users account";
}  // namespace detail

/// One editor's setup: "usermenu", "commands", "popup", "replace",
/// "urlhandlers", "buttons", "dlgbuttons", "ctcpreply".
[[nodiscard]] inline EditListPreset editlist_preset(std::string_view which) {
    using R = std::vector<std::vector<std::string>>;
    if (which == "usermenu")
        return {"User menu - ircpp", "Name", "Command", "",
                R{{"Leave Channel", "part"}, {"Join Channel...", "getstr # join \"Enter Channel to Join:\""},
                  {"Server Links", "quote LINKS"}, {"Ping Server", "ping"}, {"TOGGLE Hide Version", "irc_hide_version"}}};
    if (which == "commands")
        return {"User Defined Commands - ircpp", "Name", "Command",
                "User Commands - Special codes:\n\n%c  =  current channel\n%e  =  current network name\n%m  =  machine info\n"
                "%n  =  your nick\n%t  =  time/date\n%v  =  ircpp version\n%2  =  word 2\n%3  =  word 3\n"
                "&2  =  word 2 to the end of line\n&3  =  word 3 to the end of line\n\neg:\n/cmd john hello\n\n"
                "%2 would be \"john\"\n&2 would be \"john hello\".",
                R{{"ACTION", "me &2"}, {"AME", "allchan me &2"}, {"ANICK", "allserv nick &2"}, {"AMSG", "allchan say &2"},
                  {"BANLIST", "quote MODE %c +b"}, {"CHAT", "dcc chat %2"}, {"DIALOG", "query %2"}, {"DMSG", "msg =%2 &3"},
                  {"EXIT", "quit"}, {"GREP", "lastlog -r -- &2"}, {"IGNALL", "ignore %2!*@* ALL"}, {"J", "join &2"},
                  {"KILL", "quote KILL %2 :&3"}, {"LEAVE", "part &2"}, {"M", "msg &2"}, {"OMSG", "msg @%c &2"},
                  {"ONOTICE", "notice @%c &2"}, {"RAW", "quote &2"}, {"SERVHELP", "quote HELP"}, {"SPING", "ping"},
                  {"SQUERY", "quote SQUERY %2 :&3"}, {"SSLSERVER", "server -ssl &2"}, {"SV", "echo ircpp %v %m"},
                  {"UMODE", "mode %n &2"}, {"UPTIME", "quote STATS u"}, {"VER", "ctcp %2 VERSION"},
                  {"VERSION", "ctcp %2 VERSION"}, {"WALLOPS", "quote WALLOPS :&2"}, {"WI", "quote WHOIS %2"},
                  {"WII", "quote WHOIS %2 %2"}}};
    if (which == "popup")
        return {"Userlist Popup menu -  ircpp", "Name", "Command", std::string{"Userlist Buttons - Special codes:\n\n"} + detail::ulbutton_codes,
                R{{"_Open Dialog Window~gtk-go-up~", "query %s"}, {"_Send a File\u2026~gtk-floppy~", "send %s"},
                  {"_User Info (WhoIs)~gtk-info~", "whois %s %s"}, {"_Add to Friends List\u2026~gtk-add~", "notify -n ASK %s"},
                  {"_Ignore~gtk-stop~", "ignore %s!*@* ALL"}, {"SUB", "O_perator Actions"}, {"Give Ops", "op %a"},
                  {"Take Ops", "deop %a"}, {"SEP", ""}, {"Give Voice", "voice %a"}, {"Take Voice", "devoice %a"},
                  {"SEP", ""}, {"SUB", "Kick/Ban"}, {"Kick", "kick %s"}, {"Ban", "ban %s"}, {"SEP", ""},
                  {"Ban *!*@*.host", "ban %s 0"}, {"Ban *!*@domain", "ban %s 1"}, {"Ban *!*user@*.host", "ban %s 2"},
                  {"Ban *!*user@domain", "ban %s 3"}, {"SEP", ""}, {"KickBan *!*@*.host", "kickban %s 0"},
                  {"KickBan *!*@domain", "kickban %s 1"}, {"KickBan *!*user@*.host", "kickban %s 2"},
                  {"KickBan *!*user@domain", "kickban %s 3"}, {"ENDSUB", ""}, {"ENDSUB", ""}}};
    if (which == "replace") return {"Replace - ircpp", "Text", "Replace with", "", R{{"teh", "the"}}};
    if (which == "urlhandlers")
        return {"URL Handlers - ircpp", "Name", "Command",
                "URL Handlers - Special codes:\n\n%s  =  the URL string\n\nPutting a ! in front of the command\n"
                "indicates it should be sent to a\nshell instead of ircpp",
                R{{"Open Link in a new Firefox Window", "!firefox -new-window %s"}}};
    if (which == "buttons")
        return {"Userlist buttons - ircpp", "Name", "Command", std::string{"Userlist Buttons - Special codes:\n\n"} + detail::ulbutton_codes,
                R{{"Op", "op %a"}, {"DeOp", "deop %a"}, {"Ban", "ban %s"},
                  {"Kick", "getstr \"bye\" \"kick %s\" \"Enter reason to kick %s:\""}, {"Sendfile", "send %s"}, {"Dialog", "query %s"}}};
    if (which == "dlgbuttons")
        return {"Dialog buttons - ircpp", "Name", "Command", std::string{"Dialog Buttons - Special codes:\n\n"} + detail::ulbutton_codes,
                R{{"WhoIs", "whois %s %s"}, {"Send", "send %s"}, {"Chat", "dcc chat %s"}, {"Clear", "clear"}, {"Ping", "ping %s"}}};
    if (which == "ctcpreply")
        return {"CTCP Replies - ircpp", "Name", "Command",
                "CTCP Replies - Special codes:\n\n%d  =  data (the whole ctcp)\n%e  =  current network name\n%m  =  machine info\n"
                "%s  =  nick who sent the ctcp\n%t  =  time/date\n%2  =  word 2\n%3  =  word 3\n"
                "&2  =  word 2 to the end of line\n&3  =  word 3 to the end of line\n\n",
                R{{"TIME", "nctcp %s TIME %t"}, {"PING", "nctcp %s PING %d"}}};
    return {};
}

struct EditListState {
    std::vector<std::vector<std::string>> rows;
    int selected = -1;
    int edit_col = -1;           ///< the selected row's cell being edited (-1 none)
    std::string edit_text;
    ScrollState scroll{};          ///< the list's; the state must live in the model
};

/// The editor: the two editable columns in a framed list, then Add, Delete,
/// Cancel and Save spread along the bottom.
[[nodiscard]] inline Node edit_list(const Ui& u, const EditListPreset& p, const EditListState& s) {
    ListState ls;
    ls.rows = s.rows;
    if (s.selected >= 0) ls.selected = {s.selected};
    ls.edit_row = s.edit_col >= 0 ? s.selected : -1;
    ls.edit_col = s.edit_col;
    ls.edit_text = s.edit_text;
    ls.scroll = &s.scroll;
    return (v(node(list_view(u, "el-list", "el-head", {{p.col1, 150}, {p.col2, 0, true}}, ls)) | grow(1, 1) | min_size(0, 0),
              node(spread_buttons(u, "el-btn", {"Add", "Delete", "Cancel", "Save"})) | margin(2, 0))
            | fill_both() | bg(u.L.ui.bg)).build();
}

// ── Text Events ─────────────────────────────────────────────────────────

struct EventFormat {
    std::string name, format;
    std::vector<std::string> args;   ///< what $1, $2 ... are
};

/// A sample of the events, with their default formats.
[[nodiscard]] inline std::vector<EventFormat> default_text_events() {
    const std::vector<std::string> nick{"Nickname"}, chan{"Channel Name"};
    return {
        {"Add Notify", "%C18*%O$t%C18$1%O added to notify list.", nick},
        {"Ban List", "%C22*%O$t%C22$1%O: %C18$2%O on %C24$4%O by %C26$3%O", {"Channel", "Banmask", "Who set the ban", "Ban time"}},
        {"Banned", "%C22*%O$tCannot join %C22$1 %O(%C20You are banned%O).", chan},
        {"Beep", "", {}},
        {"Capability List", "%C23*%O$tCapabilities supported: %C29$2%O", {"Server Name", "Capabilities"}},
        {"Change Nick", "%C24*%O$t%C28$1%O is now known as %C18$2%O", {"Old nickname", "New nickname"}},
        {"Channel Action", "%C18*$t%B$1%O $2", {"Nickname", "The action", "Mode char", "Identified text"}},
        {"Channel Creation", "%C22*%O$tChannel %C22$1%O created %C24$2%O", {"The channel", "The time"}},
        {"Channel Message", "%C18%H<%H$4$1%C18%H>%H%O$t$2", {"Nickname", "The text", "Mode char", "Identified text"}},
        {"Channel Mode Generic", "%C22*%O$t%C26$1%O sets mode %C24$2$3%O on %C22$4%O", {"Nickname", "The sign", "The mode", "The channel"}},
        {"Channel Msg Hilight", "%C19%H<%H$4%B$1%B%H>%H$t$2%O", {"Nickname", "The text", "Mode char", "Identified text"}},
        {"Channel Notice", "-%C18$1%C/%C22$2%C-$t$3%O", {"Who it's from", "The Channel it's going to", "The message"}},
        {"Connected", "%C23*%O$tConnected. Now logging in.", {}},
        {"Disconnected", "%C20*%O$tDisconnected (%C20$1%O)", {"Error"}},
        {"Generic Message", "$1$t$2", {"Left message", "Right message"}},
        {"Invited", "%C24*%O$tYou have been invited to %C22$1%O by %C18$2%O (%C29$3%O)", {"Channel Name", "Nick of person who invited you", "Server Name"}},
        {"Join", "%C23*$t$1 ($3%C23) has joined", {"The nick of the joining person", "The channel being joined", "The host of the person", "The account of the person"}},
        {"Kick", "%C22*%O$t%C26$1%C has kicked %C18$2%C from %C22$3%C (%C24$4%O)", {"The nickname of the kicker", "The person being kicked", "The channel", "The reason"}},
        {"Message Send", "%O>%C18$1%C<%O$t$2", {"Receiver", "Message"}},
        {"Motd", "%C29*%O$t%C29$1%O", {"Text", "Server Name", "Raw Numeric or Identifier"}},
        {"Notice", "%O-%C18$1%O-$t$2", {"Who it's from", "The message"}},
        {"Part", "%C24*$t$1 ($2%C24) has left", {"The nick of the person leaving", "The host of the person", "The channel"}},
        {"Private Message", "%C18*%C18$3$1*%O$t$2", {"Nickname", "The message", "Identified text"}},
        {"Quit", "%C24*$t$1 has quit ($2)", {"Nick", "Reason", "Host"}},
        {"Server Text", "%C29*%O$t$1", {"Text", "Server Name", "Raw Numeric or Identifier"}},
        {"Topic", "%C22*%O$tTopic for %C22$1%C is: $2%O", {"Channel", "Topic"}},
        {"Topic Change", "%C22*%O$t%C26$1%C has changed the topic to: $2%O", {"Nick of person who changed the topic", "Topic", "Channel"}},
        {"Your Action", "%C20*$t%B$1%B %C30$2%O", {"Nickname", "The action", "Mode char"}},
        {"Your Message", "%C20%H<%H$4$1%H>%H%O%C30$t$2%O", {"Nickname", "The text", "Mode char", "Identified text"}},
    };
}

/// A format with its $-arguments filled in, as mIRC codes: %C -> ^C,
/// %B ^B, %O ^O, %U ^_, %I ^], %H ^H, %R ^V, $t a tab, %% a %.
[[nodiscard]] inline std::string format_event(std::string_view fmt, const std::vector<std::string>& args) {
    std::string out;
    for (std::size_t i = 0; i < fmt.size(); ++i) {
        const char c = fmt[i];
        if (c == '%' && i + 1 < fmt.size()) {
            switch (fmt[++i]) {
                case 'C': out += '\003'; break;
                case 'B': out += '\002'; break;
                case 'O': out += '\017'; break;
                case 'U': out += '\037'; break;
                case 'I': out += '\035'; break;
                case 'H': out += '\010'; break;
                case 'R': out += '\026'; break;
                case '%': out += '%'; break;
                default: out += '%'; out += fmt[i]; break;
            }
        } else if (c == '$' && i + 1 < fmt.size() && fmt[i + 1] == 't') {
            out += '\t'; ++i;
        } else if (c == '$' && i + 1 < fmt.size() && fmt[i + 1] >= '1' && fmt[i + 1] <= '9') {
            const std::size_t n = static_cast<std::size_t>(fmt[++i] - '1');
            if (n < args.size()) out += args[n];
        } else out += c;
    }
    return out;
}

/// Sample arguments for an event's preview.
[[nodiscard]] inline std::vector<std::string> sample_args(const EventFormat& e) {
    std::vector<std::string> a;
    for (std::size_t i = 0; i < e.args.size(); ++i) {
        const std::string& h = e.args[i];
        if (h.find("ick") != std::string::npos || h == "Receiver" || h.starts_with("Who")) a.push_back(i == 0 ? "alice" : "bob");
        else if (h.find("hannel") != std::string::npos) a.push_back("#ircpp");
        else if (h == "Mode char") a.push_back("@");
        else if (h == "Identified text" || h.starts_with("Raw")) a.push_back("");
        else if (h.find("ost") != std::string::npos) a.push_back("~alice@user/alice");
        else if (h.starts_with("Server")) a.push_back("irc.libera.chat");
        else a.push_back(i == 1 ? "hello there" : h);
    }
    return a;
}

struct TextEventsState {
    std::vector<EventFormat> events = default_text_events();
    int selected = 8;              ///< "Channel Message"
    int edit = -1;                 ///< editing the selected row's Text
    std::string edit_text;
    ChatState preview;             ///< what Test All / an edit printed
    ScrollState scroll{};          ///< the list's; the state must live in the model
};

[[nodiscard]] inline Node text_events(const Ui& u, const TextEventsState& s) {
    const Look& L = u.L;
    ListState ev;
    for (const EventFormat& e : s.events) ev.rows.push_back({e.name, e.format});
    if (s.selected >= 0) ev.selected = {s.selected};
    if (s.edit >= 0) { ev.edit_row = s.selected; ev.edit_col = 1; ev.edit_text = s.edit_text; }
    ev.scroll = &s.scroll;
    ListState args;
    if (s.selected >= 0 && s.selected < static_cast<int>(s.events.size()))
        for (std::size_t i = 0; i < s.events[static_cast<std::size_t>(s.selected)].args.size(); ++i)
            args.rows.push_back({"$" + std::to_string(i + 1), s.events[static_cast<std::size_t>(s.selected)].args[i]});
    Look pl = L;
    pl.prefs.stamp = false;
    const Ui pu{pl, u.c};
    return (v(node(list_view(u, "te-list", "te-head", {{"Event", 160}, {"Text", 0, true}}, ev)) | height(250),
              node(list_view(u, "te-args", "te-ahead", {{"$ Number", 90}, {"Description", 0, true}}, args)) | grow(1, 1) | min_size(0, 0),
              node(xtext(pu, "te-preview", s.preview, u.c.size.x)) | height(75),
              node(spread_buttons(u, "te-btn", {"Save As...", "Load From...", "Test All", "OK"}, {}, 4)))
            | fill_both() | bg(L.ui.bg)).build();
}

// ── Keyboard Shortcuts ──────────────────────────────────────────────────

struct KeyBinding {
    std::string key, action, data1, data2;
};

[[nodiscard]] inline std::vector<KeyBinding> default_key_bindings(bool mac = false) {
    const std::string P = mac ? "\u2318" : "Ctrl+";
    const std::string A = mac ? "\u2325" : "Alt+";
    std::vector<KeyBinding> k{{P + "Page Up", "Change Page", "-1", "Relative"}, {P + "Page Down", "Change Page", "1", "Relative"}};
    for (int i = 9; i >= 1; --i) k.push_back({A + std::to_string(i), "Change Page", std::to_string(i), ""});
    k.push_back({A + "`", "Change Page", "auto", ""});
    const char* ins[][2] = {{"o", "\\017"}, {"b", "\\002"}, {"k", "\\003"}, {"i", "\\035"}, {"u", "\\037"}, {"r", "\\026"}};
    for (const auto& [key, code] : ins) k.push_back({P + static_cast<char>(std::toupper(key[0])), "Insert in Buffer", code, ""});
    k.insert(k.end(), {{"Shift+Page Down", "Change Selected Nick", "", ""}, {"Shift+Page Up", "Change Selected Nick", "Up", ""},
                       {"Page Down", "Scroll Page", "Down", ""}, {P + "Home", "Scroll Page", "Top", ""},
                       {P + "End", "Scroll Page", "Bottom", ""}, {"Page Up", "Scroll Page", "Up", ""},
                       {"Shift+Down", "Scroll Page", "+1", ""}, {"Shift+Up", "Scroll Page", "-1", ""},
                       {"Down", "Next Command", "", ""}, {"Up", "Last Command", "", ""}, {"Tab", "Complete nick/command", "", ""},
                       {"Shift+Tab", "Complete nick/command", "Previous", ""}, {"Space", "Check For Replace", "", ""},
                       {"Return", "Check For Replace", "", ""}, {"Enter", "Check For Replace", "", ""},
                       {P + "Tab", "Complete nick/command", "Up", ""}, {A + "Left", "Move front tab left", "", ""},
                       {A + "Right", "Move front tab right", "", ""}, {P + "Shift+Page Up", "Move tab family left", "", ""},
                       {P + "Shift+Page Down", "Move tab family right", "", ""}, {"F9", "Run Command", "/GUI MENU TOGGLE", ""}});
    return k;
}

/// What the help label says about an action (\002 marks bold).
[[nodiscard]] inline std::string key_action_help(std::string_view a) {
    if (a == "Run Command")
        return "The \002Run Command\002 action runs the data in Data 1 as if it had been typed into the entry box where you "
               "pressed the key sequence. Thus it can contain text (which will be sent to the channel/person), commands or user "
               "commands. When run all \002\\n\002 characters in Data 1 are used to deliminate separate commands so it is "
               "possible to run more than one command. If you want a \002\\\002 in the actual text run then enter \002\\\\\002";
    if (a == "Change Page")
        return "The \002Change Page\002 command switches between pages in the notebook. Set Data 1 to the page you want to "
               "switch to. If Data 2 is set to anything then the switch will be relative to the current position. Set Data 1 "
               "to auto to switch to the page with the most recent and important activity (queries first, then channels with "
               "hilight, channels with dialogue, channels with other data)";
    if (a == "Insert in Buffer")
        return "The \002Insert in Buffer\002 command will insert the contents of Data 1 into the entry where the key sequence "
               "was pressed at the current cursor position";
    if (a == "Scroll Page")
        return "The \002Scroll Page\002 command scrolls the text widget up or down one page or one line. Set Data 1 to either "
               "Top, Bottom, Up, Down, +1 or -1.";
    if (a == "Last Command")
        return "The \002Last Command\002 command sets the entry to contain the last command entered - the same as pressing up in a shell";
    if (a == "Next Command")
        return "The \002Next Command\002 command sets the entry to contain the next command entered - the same as pressing down in a shell";
    if (a == "Complete nick/command")
        return "This command changes the text in the entry to finish an incomplete nickname or command. If Data 1 is set then "
               "double-tabbing in a string will select the last nick, not the next";
    if (a == "Change Selected Nick")
        return "This command scrolls up and down through the list of nicks. If Data 1 is set to anything it will scroll up, else it scrolls down";
    if (a == "Check For Replace")
        return "This command checks the last word entered in the entry against the replace list and replaces it if it finds a match";
    if (a == "Move front tab left") return "This command moves the front tab left by one";
    if (a == "Move front tab right") return "This command moves the front tab right by one";
    if (a == "Move tab family left") return "This command moves the current tab family to the left";
    if (a == "Move tab family right") return "This command moves the current tab family to the right";
    return "Select a row to get help information on its Action.";
}

namespace detail {
/// a wrapped paragraph in the UI font, \002 toggling bold
[[nodiscard]] inline Node bold_marked(const Ui& u, std::string_view s, Rgb ink) {
    std::vector<Node> words;
    bool b = false;
    std::string w;
    const auto flush = [&] {
        if (w.empty()) return;
        Node t = Node(text_owned(w) | font(u.L.ui_size) | fg(ink));
        if (b) { t.style().text.set |= text_bits::weight; t.style().text.weight = FontWeight::bold; }
        words.push_back(std::move(t));
        w.clear();
    };
    for (char c : s) {
        if (c == '\002') { flush(); b = !b; continue; }
        w += c;
        if (c == ' ') flush();
    }
    flush();
    return (h_list(std::move(words)) | wrap | align(Align::start) | fill_width()).build();
}
}  // namespace detail

struct KeysState {
    std::vector<KeyBinding> keys = default_key_bindings();
    int selected = -1;
    ScrollState scroll{};          ///< the list's; the state must live in the model
};

[[nodiscard]] inline Node keyboard_shortcuts(const Ui& u, const KeysState& s) {
    ListState ls;
    for (const KeyBinding& k : s.keys) ls.rows.push_back({k.key, k.action, k.data1, k.data2});
    if (s.selected >= 0) ls.selected = {s.selected};
    ls.scroll = &s.scroll;
    const std::string help = s.selected >= 0 && s.selected < static_cast<int>(s.keys.size())
                           ? key_action_help(s.keys[static_cast<std::size_t>(s.selected)].action)
                           : key_action_help("");
    return (v(node(list_view(u, "ks-list", "ks-head", {{"Key", 200}, {"Action", 160}, {"Data1", 0, true}, {"Data2", 80}}, ls))
                  | grow(1, 1) | min_size(0, 0),
              node(detail::bold_marked(u, help, u.L.ui.fg)) | min_size(0, 90) | margin(6, 8, 2, 8),
              node(spread_buttons(u, "ks-btn", {"Add", "Delete", "Cancel", "Save"})) | margin(2, 0))
            | fill_both() | bg(u.L.ui.bg)).build();
}

// ── Preferences > Sounds ────────────────────────────────────────────────

struct SoundsState {
    std::vector<std::pair<std::string, std::string>> events;   ///< (event, sound file)
    int selected = -1;
    ScrollState scroll{};          ///< the list's; the state must live in the model
};

/// The events and their sound files, then "Sound file:", its entry,
/// Browse... and Play.
[[nodiscard]] inline Node sounds_page(const Ui& u, const SoundsState& s) {
    ListState ls;
    for (const auto& [e, f] : s.events) ls.rows.push_back({e, f});
    if (s.selected >= 0) ls.selected = {s.selected};
    ls.scroll = &s.scroll;
    const std::string file = s.selected >= 0 && s.selected < static_cast<int>(s.events.size())
                           ? s.events[static_cast<std::size_t>(s.selected)].second : std::string{};
    return (v(node(list_view(u, "snd-list", "snd-head", {{"Event", 200}, {"Sound file", 0, true}}, ls)) | grow(1, 1) | min_size(120, 0),
              v(label(u, "Sound file:"),
                h(node(entry(u, "snd-file", file)), node(button(u, "snd-btn", "_Browse...", {}, 0)),
                  node(button(u, "snd-btn", "_Play", {.icon = Node(text<"\u25B6"> | glyph_size(10) | fg(u.L.ui.fg))}, 1)))
                  | gap(4) | align(Align::center) | fill_width())
                  | gap(2) | margin(8, 0, 0, 0) | fill_width())
            | pad(6) | fill_both()).build();
}

}  // namespace ircpp
