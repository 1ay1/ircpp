#pragma once
// ircpp/windows.hpp — the other windows
//
//   network_list      "Network List - ircpp"
//   network_edit      "Edit Libera.Chat - ircpp"
//   preferences       "Preferences - ircpp", every page
//   channel_list      "Channel List (Libera.Chat) - ircpp"
//   ban_list          "Ban List (#ircpp) - ircpp"
//   file_transfers    "Uploads and Downloads - ircpp"
//   utility_list      a plain list and a row of buttons
//   about             "About ircpp"
//
// The utility windows are in utility.hpp, the Settings editors in
// editors.hpp, the bouncer in bouncer.hpp, the menus and prompts in
// popups.hpp.
//
// Each takes its state and returns the window's content (the OS draws the
// title bar). Sizes are the GTK defaults, in window_size().

#include "dialog.hpp"
#include "editors.hpp"
#include "listview.hpp"
#include "logo.hpp"
#include "menu.hpp"

#include <array>
#include <string>
#include <vector>

namespace ircpp::ui {

/// The default size of each window.
[[nodiscard]] inline Vec2 window_size(std::string_view which) {
    if (which == "main") return {1120, 720};
    if (which == "network-list") return {360, 540};
    if (which == "network-edit") return {460, 680};
    if (which == "preferences") return {780, 560};
    if (which == "channel-list") return {640, 480};
    if (which == "ban-list") return {700, 300};
    if (which == "file-transfers") return {700, 280};
    if (which == "dcc-chat") return {550, 180};
    if (which == "about") return {380, 400};
    if (which == "friends") return {400, 250};
    if (which == "url-grabber") return {400, 256};
    if (which == "raw-log" || which == "mentions") return {640, 320};
    if (which == "plugins" || which == "ignore-list") return {700, 300};
    if (which == "jump-to") return {360, 320};
    if (which == "edit-list") return {450, 250};
    if (which == "text-events") return {600, 455};
    if (which == "keys") return {600, 360};
    if (which == "bouncer") return {560, 420};
    return {500, 360};
}

/// The smallest each window may be resized to: where its content still fits
/// without anything overlapping or being cut off.
[[nodiscard]] inline Vec2 window_min_size(std::string_view which) {
    if (which == "main") return {360, 240};
    if (which == "network-list") return {340, 520};
    if (which == "network-edit") return {420, 660};
    return {240, 160};
}

// ── Dialog grid ─────────────────────────────────────────────────────────
//
// One set of measurements for every dialog, so their edges, labels and
// buttons line up with each other.

namespace form {
inline constexpr float edge = 14;            ///< window padding
inline constexpr float label_w = 100;        ///< the caption column of a form
inline constexpr float row_gap = 6;          ///< between rows
inline constexpr float column_gap = 8;       ///< between a caption and its control, between buttons
inline constexpr float under_heading = 8;    ///< a section heading and its first row
inline constexpr float section_gap = 16;     ///< between sections
inline constexpr float button_w = 84;        ///< the narrowest push button

[[nodiscard]] inline auto space(float hgt) { return box() | size(0, hgt); }

/// The height of a column of `n` push buttons: a list beside them is never shorter.
[[nodiscard]] inline float buttons_h(const Ui& u, int n) { return n * u.L.skin->control_h + (n - 1) * row_gap; }

/// A rule and the row of buttons at the foot of a dialog.
template <class Row>
[[nodiscard]] Node actions(const Ui& u, Row&& row) {
    return (v(space(12), node(paint::separator(u.L)), space(12), std::forward<Row>(row))).build();
}
}  // namespace form

/// "Caption:  [control.........]" on the form grid.
[[nodiscard]] inline Node form_row(const Ui& u, std::string_view lbl, Node control, bool sensitive = true) {
    return (h(label_c(u, lbl, sensitive ? u.L.ui.fg : u.L.ui.dim) | width(form::label_w),
              node(std::move(control)) | grow(1, 1))
            | gap(form::column_gap) | align(Align::center)).build();
}

// ── Network List ────────────────────────────────────────────────────────

struct NetworkListState {
    std::string nick1 = "ircpp", nick2 = "ircpp_", nick3 = "ircpp__", user = "ircpp";
    std::vector<std::string> networks;
    std::vector<int> favourites;
    int selected = 0;
    std::string filter;
    bool skip = false, favourites_only = false;
    ScrollState scroll{};
    int focus = -1;               ///< the entry with the caret: 0-3 user fields, 4 the filter (-1 none)
    int edit_row = -1;            ///< a network being renamed in place
    std::string edit_text;
    int caret = -1, anchor = -1;  ///< the focused entry's caret and selection anchor (bytes; -1: end / none)
    /// written by the view: caret positions of the entries 0-4 and the rename cell
    mutable std::array<std::vector<float>, 6> xs{};
};

namespace detail {
/// EntryOpts for a dialog entry that may have the caret.
[[nodiscard]] inline EntryOpts field_opts(bool focused, int caret, int anchor, std::string_view value,
                                          std::vector<float>* xs = nullptr) {
    EntryOpts o{.focused = focused, .xs = xs};
    if (!focused) return o;
    o.caret = caret;
    if (anchor >= 0) { o.sel_from = anchor; o.sel_to = caret < 0 ? static_cast<int>(value.size()) : caret; }
    return o;
}
}  // namespace detail

[[nodiscard]] inline Node network_list(const Ui& u, const NetworkListState& s) {
    const auto row = [&](std::string_view lbl, std::string_view value, std::size_t i) {
        return form_row(u, lbl, entry(u, "nl-user", value, detail::field_opts(s.focus == static_cast<int>(i), s.caret, s.anchor, value, &s.xs[i]), i));
    };
    ListState ls;
    for (const auto& n : s.networks) ls.rows.push_back({n});
    ls.selected = {s.selected};
    ls.bold = s.favourites;
    ls.headers = false;
    ls.scroll = &s.scroll;
    ls.edit_row = s.edit_row;
    ls.edit_col = s.edit_row >= 0 ? 0 : -1;
    ls.edit_text = s.edit_text;
    ls.edit_caret = s.caret;
    ls.edit_anchor = s.anchor;
    ls.edit_xs = &s.xs[5];
    Node list = list_view(u, "nl-net", "nl-head", {{"Network", 0, true}}, ls);
    const auto side_btn = [&](std::string_view l, std::size_t i) {
        return button(u, "nl-btn", l, {.min_width = form::button_w}, i);
    };
    // a compact column: the list beside it sets the window's height
    constexpr float side_gap = 4;
    Node buttons = (v(node(side_btn("_Add", 0)), node(side_btn("_Remove", 1)), node(side_btn("_Edit\u2026", 2)),
                      node(side_btn("_Sort", 3)), node(side_btn("_Favor", 4)))
                    | gap(side_gap)).build();
    const float buttons_h = 5 * u.L.skin->control_h + 4 * side_gap;
    constexpr float under = 6, section = 12;
    return (v(heading(u, "User Information"), form::space(under),
              v(node(row("_Nick name:", s.nick1, 0)), node(row("Second choice:", s.nick2, 1)),
                node(row("Third choice:", s.nick3, 2)), node(row("_User name:", s.user, 3))) | gap(form::row_gap),
              form::space(section),
              heading(u, "Networks"), form::space(under),
              node(entry(u, "nl-find", s.filter, [&] {
                  EntryOpts o = detail::field_opts(s.focus == 4, s.caret, s.anchor, s.filter, &s.xs[4]);
                  o.placeholder = "Find a network";
                  return o;
              }())),
              form::space(form::row_gap),
              h(node(list) | grow(1, 1) | min_size(0, buttons_h), node(std::move(buttons)))
                  | gap(form::column_gap) | grow(1, 1) | min_size(0, buttons_h),   // never shorter than its buttons
              form::space(form::row_gap),
              node(check(u, "nl-fav", s.favourites_only, "Show favorites only")),
              node(check(u, "nl-skip", s.skip, "Skip network list on startup")),
              form::space(10),
              // the action area: a secondary button on the left, as GTK lays them out
              h(node(button(u, "nl-btn", "_Bouncer\u2026", {}, 5)), spacer(),
                node(button(u, "nl-close", "_Close", {.min_width = form::button_w})),
                node(button(u, "nl-connect", "C_onnect", {.is_default = true, .min_width = form::button_w})))
                  | gap(form::column_gap))
            | pad(form::edge) | fill_both() | bg(u.L.ui.bg)).build();
}

// ── Edit Network ────────────────────────────────────────────────────────

struct NetworkEditState {
    std::string name = "Libera.Chat";
    int tab = 0;
    std::vector<std::string> servers{"irc.libera.chat/6697"};
    std::vector<std::vector<std::string>> autojoin{{"#ircpp", ""}, {"#libera", ""}};
    std::vector<std::string> commands;
    bool selected_only = false, autoconnect = true, bypass_proxy = true, ssl = true, invalid_certs = false, global_info = true;
    std::string nick, nick2, real, user;
    std::string login = "SASL (username + password)";
    std::string password;
    std::string charset = "UTF-8 (Unicode)";
    int focus = -1;               ///< the entry with the caret (ne-entry i), -1 none
    int selected = 0;             ///< the row selected in the page's list
    int edit_row = -1, edit_col = -1;   ///< a list cell being edited in place
    std::string edit_text;
    int caret = -1, anchor = -1;  ///< the focused entry's caret and selection anchor
    /// written by the view: caret positions of ne-entry 0-4 and the list cell
    mutable std::array<std::vector<float>, 6> xs{};
};

[[nodiscard]] inline Node network_edit(const Ui& u, const NetworkEditState& s) {
    ListState ls;
    std::vector<Column> cols;
    if (s.tab == 0) { for (const auto& x : s.servers) ls.rows.push_back({x}); ls.headers = false; cols = {{"Server", 0, true}}; }
    else if (s.tab == 1) { ls.rows = s.autojoin; cols = {{"Channel", 0, true}, {"Key (Password)", 0, true}}; }
    else { for (const auto& x : s.commands) ls.rows.push_back({x}); ls.headers = false; cols = {{"Command", 0, true}}; }
    if (s.selected >= 0 && s.selected < static_cast<int>(ls.rows.size())) ls.selected = {s.selected};
    ls.edit_row = s.edit_row;
    ls.edit_col = s.edit_col;
    ls.edit_text = s.edit_text;
    ls.edit_caret = s.caret;
    ls.edit_anchor = s.anchor;
    ls.edit_xs = &s.xs[5];
    Node tabs = notebook_tabs(u, "ne-tab", {"Servers", "Autojoin channels", "Connect commands"},
                              static_cast<std::size_t>(s.tab));
    Node side = (v(node(button(u, "ne-btn", "_Add", {.min_width = form::button_w}, 0)),
                   node(button(u, "ne-btn", "_Remove", {.min_width = form::button_w}, 1)),
                   node(button(u, "ne-btn", "_Edit", {.min_width = form::button_w}, 2)))
                 | gap(form::row_gap)).build();
    const bool g = s.global_info;
    const auto field = [&](std::string_view lbl, std::string_view value, std::size_t i, bool sens, bool pw = false) {
        EntryOpts o = detail::field_opts(s.focus == static_cast<int>(i), s.caret, s.anchor, value, &s.xs[i]);
        o.sensitive = sens;
        o.password = pw;
        if (pw) { o.sel_from = o.sel_to = -1; }
        return form_row(u, lbl, entry(u, "ne-entry", value, o, i), sens);
    };
    const auto picker = [&](std::string_view lbl, std::string_view id, std::string_view value) {
        return form_row(u, lbl, combo(u, id, value));
    };
    const auto chk = [&](std::string_view l, bool on, std::size_t i) { return check(u, "ne-check", on, l, true, i); };
    return (v(node(std::move(tabs)), form::space(form::column_gap),
              h(node(list_view(u, "ne-list", "ne-head", cols, ls)) | grow(1, 1) | min_size(0, form::buttons_h(u, 3)), node(std::move(side)))
                  | gap(form::column_gap) | grow(1, 1) | min_size(0, form::buttons_h(u, 3)),   // never shorter than its buttons
              form::space(form::section_gap - 4),
              v(node(chk("Connect to selected server only", s.selected_only, 0)),
                node(chk("Connect to this network automatically", s.autoconnect, 1)),
                node(chk("Bypass proxy server", s.bypass_proxy, 2)),
                node(chk("Use SSL for all the servers on this network", s.ssl, 3)),
                node(chk("Accept invalid SSL certificates", s.invalid_certs, 4)),
                node(chk("Use global user information", s.global_info, 5))) | gap(1),
              form::space(form::section_gap - 4),
              v(node(field("_Nick name:", s.nick, 0, !g)), node(field("Second choice:", s.nick2, 1, !g)),
                node(field("Rea_l name:", s.real, 2, !g)), node(field("_User name:", s.user, 3, !g)),
                node(picker("Login method:", "ne-login", s.login)),
                node(field("Password:", s.password, 4, true, true)),
                node(picker("Character set:", "ne-charset", s.charset))) | gap(form::row_gap),
              node(form::actions(u, h(spacer(), node(button(u, "ne-close", "_Close", {.is_default = true, .min_width = form::button_w}))))))
            | pad(form::edge) | fill_both() | bg(u.L.ui.bg)).build();
}

// ── Settings (Preferences) ──────────────────────────────────────────────
//
// A few pages of things worth changing, each a column of cards: a card is a
// titled group of rows, a row is its label (and a line of help under it)
// with its control on the right — a switch, a dropdown, a stepper or an
// entry. Everything applies as it changes.

struct Setting {
    enum Kind { header, toggle, toggle_right, spin, entry_, file, combo_, note, alert_row, swatches, button_ } kind = toggle;
    std::string label;
    std::string value;        ///< "1"/"0" for toggles; the text / number / chosen item otherwise
    std::string unit;         ///< spin: "px", "lines", ...
    bool sensitive = true;
    std::string help{};       ///< a line under the label
};

/// The pages, in the sidebar's order: (group, pages); one group, no title.
[[nodiscard]] inline const std::vector<std::pair<std::string, std::vector<std::string>>>& pref_categories() {
    static const std::vector<std::pair<std::string, std::vector<std::string>>> c{
        {"", {"Appearance", "Chat", "Typing", "Notifications", "Automation", "Logging", "Your Commands"}},
    };
    return c;
}

/// The glyph beside a page in the sidebar.
[[nodiscard]] inline std::string_view pref_icon(std::string_view page) {
    if (page == "Appearance") return "\u25d0";
    if (page == "Chat") return "#";
    if (page == "Typing") return "\u270e";
    if (page == "Notifications") return "\u25c9";
    if (page == "Automation") return "\u21bb";
    if (page == "Logging") return "\u2261";
    if (page == "Your Commands") return "/";
    return "\u2022";
}

/// Every settings page, with its defaults.
[[nodiscard]] inline std::vector<Setting> pref_page(std::string_view page, bool = false) {
    using S = Setting;
    const auto H = [](std::string l) { return S{S::header, std::move(l)}; };
    const auto T = [](std::string l, bool on, std::string help = {}) { return S{S::toggle, std::move(l), on ? "1" : "0", {}, true, std::move(help)}; };
    const auto N = [](std::string l, std::string v, std::string unit, std::string help = {}) {
        return S{S::spin, std::move(l), std::move(v), std::move(unit), true, std::move(help)};
    };
    const auto E = [](std::string l, std::string v, std::string help = {}) { return S{S::entry_, std::move(l), std::move(v), {}, true, std::move(help)}; };
    const auto C = [](std::string l, std::string v, std::string help = {}) { return S{S::combo_, std::move(l), std::move(v), {}, true, std::move(help)}; };
    const auto B = [](std::string l, std::string button, std::string help = {}) { return S{S::button_, std::move(l), std::move(button), {}, true, std::move(help)}; };
    if (page == "Appearance") return {
        H("Look"), C("Theme", "ircpp", "The colours of every window and of the chat"), T("Dark mode", false),
        C("Glow", "As the theme", "Selections, focus and accents shine in their colour"),
        C("See-through window", "As the theme", "Glass panes; on macOS the desktop shows through"),
        H("Chat text"), C("Font", ""), N("Text size", "13", "px"), T("Show timestamps", true),
        C("Timestamp format", "13:45"),
        T("Colored nicknames", true, "Everyone's nickname in a colour of its own"),
        H("Layout"), C("Channels", "Sidebar", "Where your channels are listed"),
        C("Channels at", "Left", "Which side of the chat; at the top or bottom they're always tabs"),
        T("Show user list", true), C("User list at", "Right"),
        T("Show topic bar", true), T("Compact lists", false, "Tighter rows in the channel and user lists")};
    if (page == "Chat") return {
        H("Messages"), C("Message layout", "Modern", "Modern groups messages under each sender's name; Classic keeps the IRC columns"),
        C("Joins, parts and modes", "Fold", "Fold keeps each run of them to one quiet line you can open; Smart shows them only for people who talked lately"),
        N("Smart: talked within", "30", "min", "With Smart, someone coming, going or renaming shows if they said something this recently"),
        T("Mark where I stopped reading", true, "A line under the last message you saw"),
        N("New group after", "5", "min", "Modern layout: a pause this long puts the sender's name over their next message again"),
        C("Following a conversation", "Dims the rest", "Click a name over its messages to follow that person: what they say, what's said to them and their partners' answers"),
        T("Suggest commands as I type /", true),
        T("Let others see when I'm typing", true, "On servers that support it (IRCv3 typing)"),
        H("Filters"), E("Hide messages containing", "", "Words or phrases, separated by commas; /a regex/ for a pattern"),
        T("Show colours in messages", true, "Off drops the colours, bold and underlines others send"),
        H("History"), T("Fetch what I missed", true, "On joining, get the messages from while you were away (servers with chathistory)"),
        N("Scrollback", "2000", "lines", "How much of each conversation to keep"),
        T("Collect links", true, "Keep the links people post in Window \u2192 Links")};
    if (page == "Typing") return {
        H("Cursor"), C("Cursor shape", "Block", "The caret in the input box"), T("Cursor blinks", true),
        H("Input box"), C("Input bar", "Flush", "Flush runs edge to edge under the chat; Framed is a box with room around it"),
        T("Show my nick by the input", true, "Click it to change your nick"),
        H("Sending"), T("Turn :shortcodes: into emoji", true, ":rocket: becomes \U0001F680 as you send it; Tab completes them"),
        C("After a completed nick", "Colon", "What Tab puts after a nick at the start of a line: \"alice: \", \"alice, \" or \"alice \""),
        C("Pasting several lines", "Ask first", "Ask before sending a long paste, send each line, or keep it in the box as one line"),
        N("Ask when pasting more than", "3", "lines"),
        H("Spelling"), T("Check spelling as I type", true, "With the system's dictionaries; nicks, channels, links and commands are never flagged"),
        C("Spelling language", "Automatic", "Automatic tells each line's language by itself where the system can")};
    if (page == "Notifications") return {
        H("Desktop notifications"), T("Notify me", true, "When someone mentions you or writes to you privately"),
        T("Even when ircpp is in front", false),
        H("Sound"), C("Play a sound", "None", "For what notifies you: mentions, private messages, channels set to every message"),
        T("Sound even when ircpp is in front", false),
        H("Highlights"), E("Also highlight", "", "Words besides your nickname, separated by commas"),
        E("Never highlight from", "", "Nicks whose messages never highlight (bots), separated by commas"),
        S{S::note, "Right-click a tab to set how much it may ask for you: every message, only mentions, or nothing."}};
    if (page == "Automation") return {
        H("Away"), N("Go away after", "0", "min", "Away when you've left the computer this long (0: never); coming back sets you back"),
        E("Away message", "I'm away from the keyboard"),
        T("Answer private messages while away", false, "Once to each person, with your away message"),
        H("Channels"), C("When I'm kicked", "Stay out"),
        T("Join channels I'm invited to", false),
        H("Nickname"), T("Take my nick back when it's free", true, "When you had to connect under another one (MONITOR, else a check each minute)"),
        H("Requests from others"), T("Answer CTCP requests", true, "VERSION, PING and TIME: off keeps your client and clock to yourself"),
        E("Version reply", "", "What VERSION answers; empty: ircpp's own"),
        B("CTCP answers", "Edit\u2026", "Your own answers to other requests")};
    if (page == "Logging") return {
        H("Logs"), T("Save conversations", true, "Plain text, a file for each channel and person, one line per message"),
        T("Save server messages too", false, "The server tab: notices, the MOTD, replies"),
        E("Log folder", "", "Empty: the usual place for this system"),
        B("Open the log folder", "Open"),
        H("Reading back"), T("Show the last lines when a tab opens", true, "From its log, where the server keeps no history of its own"),
        N("Lines to show", "50", "lines")};
    if (page == "Your Commands") return {
        H("What scripts used to do"),
        B("Your commands", "Edit\u2026", "Commands of your own: /greet bob runs what you say /greet does"),
        B("Replace as you type", "Edit\u2026", "Words swapped as you send them (teh \u2192 the)"),
        B("Your menu", "Edit\u2026", "A menu in the menu bar with commands of your own"),
        B("User list buttons", "Edit\u2026", "The buttons under the user list"),
        B("CTCP answers", "Edit\u2026", "Your own answers to CTCP requests"),
        S{S::note, "Built in: /seen, /shrug, /tableflip, /unflip, /lenny, /slap, :shortcodes:, auto-away, smart filter, logs."}};
    return {};
}

/// The spell checker's dictionaries, for "Spelling language" (the program
/// fills it in when it finds its checker).
[[nodiscard]] inline std::vector<std::string>& spell_languages() {
    static std::vector<std::string> v;
    return v;
}

/// The choices of a dropdown row (its first is the default). `fonts`: the
/// installed monospace families, for "Font".
[[nodiscard]] inline std::vector<std::string> pref_choices(std::string_view label, const std::vector<std::string>& fonts = {}) {
    if (label == "Glow") return {"As the theme", "Off", "Soft", "Bright"};
    if (label == "See-through window") return {"As the theme", "Solid", "A little", "A lot"};
    if (label == "Theme") {
        std::vector<std::string> v;
        for (const Skin& s : skins()) v.emplace_back(s.name);
        return v;
    }
    if (label == "Font") return fonts;
    if (label == "Following a conversation") return {"Dims the rest", "Hides the rest"};
    if (label == "Channels at") return {"Left", "Right", "Top", "Bottom"};
    if (label == "User list at") return {"Right", "Left"};
    if (label == "Channels") return {"Sidebar", "Tabs"};
    if (label == "Message layout") return {"Modern", "Classic"};
    if (label == "Joins, parts and modes") return {"Fold", "Show", "Hide", "Smart"};
    if (label == "Cursor shape") return {"Block", "Bar", "Underline"};
    if (label == "Input bar") return {"Flush", "Framed"};
    if (label == "Timestamp format") return {"13:45", "13:45:09", "1:45 PM"};
    if (label == "After a completed nick") return {"Colon", "Comma", "Space"};
    if (label == "Pasting several lines") return {"Ask first", "Send each line", "Keep as one line"};
    if (label == "When I'm kicked") return {"Stay out", "Rejoin at once", "Rejoin after 10 s", "Rejoin after a minute"};
    if (label == "Play a sound") {
#if defined(__APPLE__)
        return {"None", "Glass", "Ping", "Pop", "Tink", "Purr", "Submarine", "Funk", "Hero", "Bottle", "Frog", "Morse", "Blow", "Basso", "Sosumi"};
#else
        return {"None", "Message", "Bell", "Complete", "Dialog"};
#endif
    }
    if (label == "Spelling language") {
        std::vector<std::string> v{"Automatic"};
        v.insert(v.end(), spell_languages().begin(), spell_languages().end());
        return v;
    }
    return {};
}

/// The saved value of a setting: "Page/Label" in `values`, else its default.
[[nodiscard]] inline std::string pref_key(std::string_view page, std::string_view label) {
    return std::string{page} + "/" + std::string{label};
}

/// A stepper's range and step.
struct SpinRange { int lo = 0, hi = 1 << 30, step = 1; };
[[nodiscard]] inline SpinRange pref_spin(std::string_view label) {
    if (label == "Text size") return {8, 32, 1};
    if (label == "Scrollback") return {100, 100000, 500};
    if (label == "New group after") return {1, 1440, 1};
    if (label == "Smart: talked within") return {1, 1440, 5};
    if (label == "Go away after") return {0, 600, 5};
    if (label == "Lines to show") return {0, 1000, 10};
    if (label == "Ask when pasting more than") return {1, 1000, 1};
    return {};
}

/// A page's rows with the saved values laid over the defaults, then the
/// `live` ones (settings that live elsewhere in the model: the theme, the
/// layout), by label.
[[nodiscard]] inline std::vector<Setting> pref_rows(std::string_view page, const std::vector<std::pair<std::string, std::string>>& values,
                                                   bool mac = false, const std::vector<std::pair<std::string, std::string>>& live = {}) {
    std::vector<Setting> rows = pref_page(page, mac);
    for (Setting& r : rows) {
        if (r.kind == Setting::header || r.kind == Setting::note || r.label.empty()) continue;
        const std::string k = pref_key(page, r.label);
        for (const auto& [key, v] : values) if (key == k) r.value = v;
        for (const auto& [key, v] : live) if (key == r.label) r.value = v;
    }
    return rows;
}

/// The entry with the caret on a settings page, and where its caret is.
struct PrefEdit {
    int row = -1;                       ///< -1: none
    int caret = -1, anchor = -1;
    std::vector<float>* xs = nullptr;   ///< written: its caret positions
};

struct PrefsState {
    std::string page = "Appearance";
    std::string note = "Changes apply right away.";
    SoundsState sounds{};
    std::vector<std::pair<std::string, std::string>> values;   ///< "Page/Label" = value: what differs from the defaults
    std::vector<std::pair<std::string, std::string>> live;     ///< label = value, shown from the model (theme, layout)
    std::vector<std::string> fonts;                            ///< the Font dropdown's families
    PrefEdit edit{};
    ScrollState scroll{};      ///< the page's; the state must live in the model
    int open = -1;             ///< the row whose dropdown is open (-1: none)
    int hover = -1;            ///< the dropdown row the keys are on
    Vec2 open_at{};            ///< the dropdown's button, in the window
};

/// The rows of the page showing.
[[nodiscard]] inline std::vector<Setting> pref_rows(const PrefsState& s, bool mac = false) {
    return pref_rows(s.page, s.values, mac, s.live);
}

namespace detail {
/// The width of a settings dropdown.
inline constexpr float pref_combo_w = 220;
}  // namespace detail

/// One settings page: its title, then a card per section. Controls:
/// id_of("pref", row) (spin arrows spin_arrow("pref", up, row)).
[[nodiscard]] inline Node pref_page_view(const Ui& u, std::string_view title, const std::vector<Setting>& rows, const PrefEdit& ed = {}) {
    const Look& L = u.L;
    const Chrome& k = L.ui;
    const float small = std::round(L.ui_size * 0.85f);
    const Rgb card_bg = L.gtk2() ? k.base : paint::raised(L);
    const Rgb rule = L.modern() ? paint::hair(L, 0.08f) : k.borders.fade(0.5f);
    std::vector<Node> out;
    out.push_back((h(text_owned(std::string{title}) | font(L.ui_size * 1.55f) | bold | fg(k.fg)) | margin(0, 0, 6, 2)).build());
    std::vector<Node> card;
    const auto flush = [&] {
        if (card.empty()) return;
        out.push_back((v_list(std::move(card)) | fill_width() | radius(L.r(L.modern() ? 10.0f : L.skin->radius)) | bg(card_bg)
                       | border(1, L.modern() ? paint::hair(L, 0.1f) : k.borders) | clip).build());
        card.clear();
    };
    const auto entry_opts = [&](const Setting& r, std::size_t i) {
        EntryOpts o{.sensitive = r.sensitive, .width = 240};
        if (static_cast<int>(i) != ed.row) return o;
        o.focused = true;
        o.caret = ed.caret;
        o.xs = ed.xs;
        if (ed.anchor >= 0) { o.sel_from = ed.anchor; o.sel_to = ed.caret < 0 ? static_cast<int>(r.value.size()) : ed.caret; }
        return o;
    };
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const Setting& r = rows[i];
        if (r.kind == Setting::header) {
            flush();
            out.push_back((h(text_owned(r.label) | font(small) | bold | fg(k.fg.fade(0.6f)))
                           | margin(out.size() > 1 ? 14.0f : 4.0f, 0, 0, 4)).build());
            continue;
        }
        const Rgb ink = r.sensitive ? k.fg : k.dim;
        Node control = gap_box(0, 0);
        switch (r.kind) {
            case Setting::toggle: case Setting::toggle_right:
                control = switch_(u, "pref", r.value == "1", r.sensitive, i);
                break;
            case Setting::combo_:
                control = combo(u, "pref", r.value, r.sensitive, detail::pref_combo_w, i);
                break;
            case Setting::spin:
                control = (h(node(spin(u, "pref", r.unit.empty() ? r.value : r.value + " " + r.unit, r.sensitive, i))) | width(150)).build();
                break;
            case Setting::entry_: case Setting::file:
                control = entry(u, "pref", r.value, entry_opts(r, i), i);
                break;
            case Setting::button_:
                control = button(u, "pref", r.value, {.sensitive = r.sensitive, .min_width = 90}, i);
                break;
            case Setting::note:
                flush();
                out.push_back((h(text_owned(r.label) | font(small) | fg(k.fg.fade(0.55f)) | wrap_text) | margin(6, 0, 0, 4) | fill_width()).build());
                continue;
            default: break;
        }
        std::vector<Node> words;
        words.push_back(Node(label_c(u, r.label, ink) | wrap_text));
        if (!r.help.empty()) words.push_back(Node(text_owned(r.help) | font(small) | fg(k.fg.fade(0.55f)) | wrap_text));
        if (!card.empty()) card.push_back((h(box() | height(1) | grow() | bg(rule)) | pad(0, 0, 0, 14) | fill_width()).build());
        card.push_back((h(v_list(std::move(words), 2) | grow(1, 1) | min_size(0, 0), node(std::move(control)))
                        | gap(16) | align(Align::center) | pad(L.dense(9, 7), L.dense(14, 12)) | min_size(0, L.dense(46, 40)) | fill_width()).build());
    }
    flush();
    return (v_list(std::move(out), L.dense(8, 6)) | pad(L.dense(22, 16), L.dense(26, 20), L.dense(26, 20), L.dense(26, 20)) | fill_width()).build();
}

/// The Settings window: the pages down the side, the page beside them, the
/// open dropdown over it all.
[[nodiscard]] inline Node preferences(const Ui& u, const PrefsState& s, bool mac = false) {
    const Look& L = u.L;
    const Chrome& k = L.ui;
    const std::vector<Setting> rows = pref_rows(s, mac);
    // the sidebar
    std::vector<Node> side;
    side.push_back((h(node(logo(26)), text<"Settings"> | font(L.ui_size * 1.15f) | bold | fg(k.fg))
                    | gap(9) | align(Align::center) | pad(2, 6, 14, 6)).build());
    std::size_t idx = 0;
    for (const auto& [group, pages] : pref_categories()) {
        if (!group.empty()) side.push_back(Node(text_owned(group) | font(L.ui_size * 0.85f) | bold | fg(k.fg.fade(0.55f)) | margin(10, 0, 4, 8)));
        for (const auto& p : pages) {
            const bool sel = p == s.page, hov = u.hov("pref-cat", idx);
            const Rgb ink = sel && L.modern() ? k.selected_bg : sel ? k.selected_fg : k.fg;
            const Rgb fill = sel ? (L.modern() ? k.selected_bg.fade(L.dark ? 0.22f : 0.13f) : k.selected_bg)
                           : hov ? k.fg.fade(0.06f) : k.bg.fade(0.0f);
            Node r = (h(h(text_owned(std::string{pref_icon(p)}) | glyph_size(L.ui_size) | fg(ink.fade(sel ? 1.0f : 0.7f))) | center | width(18),
                        label_c(u, p, ink))
                      | gap(8) | align(Align::center) | pad(0, 10) | height(L.dense(32, 28)) | fill_width() | radius(L.r(L.modern() ? 7.0f : L.skin->radius))
                      | bg(fill)).build();
            r.style().id = node_id("pref-cat", idx);
            r.style().cursor = CursorShape::arrow;
            side.push_back(std::move(r));
            ++idx;
        }
    }
    side.push_back(spacer());
    side.push_back((node(button(u, "pref-close", "Done", {.is_default = true, .min_width = 0}))
                    | fill_width()).build());
    Node sidebar = (v_list(std::move(side), 3) | pad(16, 12) | width(196) | fill_height()
                    | bg(L.modern() ? mix(k.bg, k.fg, L.dark ? 0.03f : 0.025f) : k.bg)).build();
    // the page
    Node scrolled = (v(node(pref_page_view(u, s.page, rows, s.edit)) | min_size(0, 0)) | align(Align::start)
                     | scroll(s.scroll) | grow(1, 1) | min_size(0, 0) | clip).build();
    scrolled.style().id = node_id("pref-area");
    Node page = (h(node(std::move(scrolled)),
                   node(s.scroll.scrollable_y() ? vscrollbar(u, s.scroll, k.fg, k.bg, "pref-sb") : Node(gap_box(0, 0))))
                 | align(Align::stretch) | grow(1, 1) | min_size(0, 0) | fill_height() | bg(k.bg)).build();
    Node body = (h(node(std::move(sidebar)), node(paint::separator(L, true)), node(std::move(page))) | fill_both() | bg(k.bg)).build();
    if (s.open < 0 || s.open >= static_cast<int>(rows.size())) return body;
    // the open dropdown, under its button (above it when there's no room)
    const Setting& r = rows[static_cast<std::size_t>(s.open)];
    const std::vector<std::string> choices = pref_choices(r.label, s.fonts);
    const float row_h = std::round(L.ui_size * 1.25f) + 10, pad_ = L.modern() ? 10.0f : 2.0f;
    const float list_h = static_cast<float>(std::min<std::size_t>(choices.size(), 10)) * row_h + pad_;
    const float under = s.open_at.y + L.skin->control_h + 4;
    float y = under;
    if (u.c.size.y > 0 && under + list_h > u.c.size.y - 6) y = std::max(6.0f, s.open_at.y - list_h - 4);
    float x = s.open_at.x;
    if (u.c.size.x > 0) x = std::clamp(x, 6.0f, std::max(6.0f, u.c.size.x - detail::pref_combo_w - 6));
    return (z(node(std::move(body)) | size(pct(100), pct(100)),
              node(dropdown_list(u, "pref-dd", choices, r.value, detail::pref_combo_w, s.hover)) | absolute(x, y))
            | fill_both()).build();
}

// ── Channel List ────────────────────────────────────────────────────────

struct ChannelListState {
    std::vector<std::vector<std::string>> channels;   ///< {name, users, topic}
    int selected = -1;
    int users_total = 0, channels_total = 0;
    std::string find;
    ScrollState scroll{};
    std::string min_users = "5", max_users = "9999";
    bool in_name = true, in_topic = true;
    bool downloading = false;     ///< a LIST reply is coming in
    bool can_download = true;     ///< the network is connected
    int sort_column = 1;          ///< 0 name, 1 users, 2 topic
    bool ascending = false;
    bool find_focused = false;
    int caret = -1, anchor = -1;  ///< the Find entry's caret and selection
    std::vector<float>* xs = nullptr;   ///< written: the Find entry's caret positions
};

[[nodiscard]] inline Node channel_list(const Ui& u, const ChannelListState& s) {
    ListState ls;
    ls.rows = s.channels;
    if (s.selected >= 0) ls.selected = {s.selected};
    ls.sort_column = s.sort_column;
    ls.ascending = s.ascending;
    ls.compact = true;
    ls.scroll = &s.scroll;
    int users = 0;
    for (const auto& r : s.channels) users += r.size() > 1 ? std::atoi(r[1].c_str()) : 0;
    const std::string caption = s.downloading && s.channels_total == 0
        ? std::string{"Downloading the channel list\u2026"}
        : "Displaying " + std::to_string(users) + "/" + std::to_string(s.users_total) + " users on " +
          std::to_string(s.channels.size()) + "/" + std::to_string(s.channels_total) + " channels.";
    const auto lrow = [&](std::string_view l, Node w) {
        return (h(label(u, l) | width(90), node(std::move(w))) | gap(12) | align(Align::center) | fill_width()).build();
    };
    EntryOpts fo{.focused = s.find_focused, .xs = s.xs};
    if (s.find_focused) {
        fo.caret = s.caret;
        if (s.anchor >= 0) { fo.sel_from = s.anchor; fo.sel_to = s.caret < 0 ? static_cast<int>(s.find.size()) : s.caret; }
    }
    Node left = (v(node(lrow("Find:", entry(u, "cl-find", s.find, fo))),
                   node(lrow("Look in:", (h(node(check(u, "cl-look", s.in_name, "Channel name", true, 0)),
                                            node(check(u, "cl-look", s.in_topic, "Topic", true, 1))) | gap(12)).build())),
                   node(lrow("Show only:", (h(label(u, "channels with"), node(spin(u, "cl-min", s.min_users)) | width(90), label(u, "to"),
                                              node(spin(u, "cl-max", s.max_users)) | width(90), label(u, "users.")) | gap(9) | align(Align::center)).build())))
                 | gap(3) | grow(1, 1) | min_size(0, 0)).build();
    const auto b = [&](std::string_view l, std::size_t i, bool sens = true) {
        return (node(button(u, "cl-btn", l, {.sensitive = sens}, i)) | fill_width()).build();
    };
    Node right = (v(node(b("_Join Channel", 0, s.selected >= 0)), node(b("Save _List\u2026", 1, !s.channels.empty())),
                    node(b(s.downloading ? "Downloading\u2026" : "_Download List", 2, s.can_download && !s.downloading)))
                  | gap(3) | width(150)).build();
    return (v(label(u, caption),
              node(list_view(u, "cl-list", "cl-head", {{"Channel", 140}, {"Users", 74, false, true}, {"Topic", 0, true}}, ls))
                  | grow(1, 1) | min_size(0, 0),
              h(node(std::move(left)), node(vline(u.L.ui.borders)), node(std::move(right))) | gap(12) | align(Align::stretch))
            | gap(12) | pad(6) | fill_both() | bg(u.L.ui.bg)).build();
}

// ── Ban List ───────────────────────────────────────────────────────────────────────

/// `modes`: which lists show (Bans, Exempts, Invites, Quiets); `can`: you
/// may change them (an operator, online).
[[nodiscard]] inline Node ban_list(const Ui& u, const std::vector<std::vector<std::string>>& bans, std::vector<int> selected,
                                   std::array<bool, 4> modes = {true, false, false, false}, bool can = true,
                                   const ScrollState* scroll = nullptr) {
    ListState ls;
    ls.rows = bans;
    ls.selected = std::move(selected);
    ls.sort_column = 3;
    ls.scroll = scroll;
    const bool any = !ls.selected.empty();
    return (v(node(list_view(u, "bl-list", "bl-head", {{"Type", 70}, {"Mask", 0, true}, {"From", 160}, {"Date", 170}}, ls))
                  | grow(1, 1) | min_size(0, 0),
              h(node(check(u, "bl-mode", modes[0], "Bans", true, 0)), node(check(u, "bl-mode", modes[1], "Exempts", true, 1)),
                node(check(u, "bl-mode", modes[2], "Invites", true, 2)), node(check(u, "bl-mode", modes[3], "Quiets", true, 3))) | gap(16),
              h(node(button(u, "bl-btn", "Remove", {.sensitive = any && can}, 0)) | grow(),
                node(button(u, "bl-btn", "Crop", {.sensitive = can && any && ls.selected.size() < bans.size()}, 1)) | grow(),
                node(button(u, "bl-btn", "Clear", {.sensitive = can && !bans.empty()}, 2)) | grow(),
                node(button(u, "bl-btn", "Refresh", {}, 3)) | grow()) | pad(5) | fill_width())
            | gap(3) | pad(3) | fill_both() | bg(u.L.ui.bg)).build();
}

// ── File Transfers ──────────────────────────────────────────────────────

[[nodiscard]] inline Node file_transfers(const Ui& u, const std::vector<std::vector<std::string>>& rows, int selected) {
    ListState ls;
    ls.rows = rows;
    if (selected >= 0) ls.selected = {selected};
    return (v(node(list_view(u, "dcc-list", "dcc-head",
                             {{"", 24}, {"Status", 80}, {"File", 0, true}, {"Size", 70, false, true}, {"Position", 70, false, true},
                              {"%", 44, false, true}, {"KB/s", 54, false, true}, {"ETA", 60}, {"Nick", 90}}, ls))
                  | grow(1, 1) | min_size(0, 0),
              h(h(node(arrow_icon('r', u.L.ui.fg, 14)), label(u, "Details")) | gap(2) | align(Align::center) | grow(),
                node(radio(u, "dcc-show", false, "Uploads", true, 0)), node(radio(u, "dcc-show", false, "Downloads", true, 1)),
                node(radio(u, "dcc-show", true, "Both", true, 2))) | gap(16) | align(Align::center),
              h(node(button(u, "dcc-btn", "Abort", {.sensitive = selected >= 0}, 0)) | grow(),
                node(button(u, "dcc-btn", "Accept", {.sensitive = false}, 1)) | grow(),
                node(button(u, "dcc-btn", "Resume", {.sensitive = false}, 2)) | grow(),
                node(button(u, "dcc-btn", "Clear", {}, 3)) | grow(),
                node(button(u, "dcc-btn", "Open Folder\u2026", {}, 4)) | grow()) | pad(2) | fill_width())
            | gap(3) | pad(3) | fill_both() | bg(u.L.ui.bg)).build();
}

// ── the plain utility windows ───────────────────────────────────────────

/// Ignore List, Friends List, URL Grabber, Plugins and Scripts, DCC Chat ...:
/// a framed list and a spread row of buttons.
[[nodiscard]] inline Node utility_list(const Ui& u, std::string_view id, const std::vector<Column>& cols,
                                       const ListState& ls, const std::vector<std::string>& buttons) {
    std::vector<Node> btns;
    for (std::size_t i = 0; i < buttons.size(); ++i)
        btns.push_back((node(button(u, std::string{id} + "-btn", buttons[i], {}, i)) | grow()).build());
    return (v(node(list_view(u, std::string{id} + "-list", std::string{id} + "-head", cols, ls)) | grow(1, 1) | min_size(0, 0),
              h_list(std::move(btns), 0) | pad(5) | fill_width())
            | gap(2) | pad(3) | fill_both() | bg(u.L.ui.bg)).build();
}

// ── About ───────────────────────────────────────────────────────────────

/// Where ircpp lives.
inline constexpr std::string_view website = "https://github.com/1ay1/ircpp";

/// The MIT License, as ircpp ships it.
inline constexpr std::string_view license_text =
    "Copyright \u00a9 2026 Ayush Bhat\n\n"
    "Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated "
    "documentation files (the \u201cSoftware\u201d), to deal in the Software without restriction, including without "
    "limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the "
    "Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:\n\n"
    "The above copyright notice and this permission notice shall be included in all copies or substantial portions "
    "of the Software.\n\n"
    "THE SOFTWARE IS PROVIDED \u201cAS IS\u201d, WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT "
    "LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT "
    "SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN "
    "ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR "
    "OTHER DEALINGS IN THE SOFTWARE.";

/// The About window: three pages behind a segmented control ("about-tab"
/// 0..2): ircpp itself, who made what it's built on, the license. The
/// link is "about-link", Close is "about-btn" 2. `sc`: the License page's
/// scroll ("about-area").
[[nodiscard]] inline Node about(const Ui& u, int page = 0, const ScrollState* sc = nullptr, std::string_view version = "0.1.0") {
    const Look& L = u.L;
    const Chrome& k = L.ui;
    const Rgb dim = k.fg.fade(0.6f);
    const float small = std::round(L.ui_size * 0.88f);
    const Rgb acc = k.selected_bg;
    const Rgb link_ink = L.dark ? (luma(acc) > 0.45f ? acc : shade(acc, 1.3f)) : (luma(acc) > 0.4f ? shade(acc, 0.7f) : acc);
    const auto card = [&](Node n) {
        return (node(std::move(n)) | fill_width() | radius(L.r(10)) | bg(L.gtk2() ? k.base : paint::raised(L))
                | border(1, L.gtk2() ? k.borders : paint::hair(L, 0.1f))).build();
    };
    Node body = gap_box(0, 0);
    if (page == 1) {
        // Credits: people and the things ircpp stands on
        const auto entry = [&](std::string_view what, std::string_view who) {
            return (h(text_owned(std::string{what}) | font(L.ui_size) | fg(k.fg) | grow(1, 1) | min_size(0, 0),
                      text_owned(std::string{who}) | font(L.ui_size) | fg(dim))
                    | gap(12) | align(Align::center) | pad(8, 14) | fill_width()).build();
        };
        const auto rule = [&] { return (h(box() | height(1) | grow() | bg(paint::hair(L, 0.08f))) | pad(0, 0, 0, 14) | fill_width()).build(); };
        body = (v(text<"Made by"> | font(small) | bold | fg(dim) | margin(0, 0, 0, 4),
                  node(card((v(node(entry("Ayush Bhat", "design and code"))) | fill_width()).build())),
                  text<"Built on"> | font(small) | bold | fg(dim) | margin(10, 0, 0, 4),
                  node(card((v(node(entry("mayag", "the GPU UI")), node(rule()), node(entry("jaal", "the app runtime")), node(rule()),
                               node(entry("OpenSSL", "TLS")), node(rule()), node(entry("IRC", "RFC 1459, 2812 and IRCv3")))
                              | fill_width()).build())))
                | gap(6) | pad(16, 20) | fill_width()).build();
    } else if (page == 2) {
        // License: the full text, scrolled
        Node text_ = (v(text<"MIT License"> | font(L.ui_size * 1.15f) | bold | fg(k.fg),
                        text_owned(std::string{license_text}) | font(small) | fg(k.fg.fade(0.85f)) | wrap_text)
                      | gap(10) | pad(16, 18) | fill_width()).build();
        if (sc != nullptr) {
            Node area = (v(node(std::move(text_))) | align(Align::start) | scroll(*sc) | grow(1, 1) | min_size(0, 0) | clip).build();
            area.style().id = node_id("about-area");
            body = (z(node(std::move(area)) | size(pct(100), pct(100)), node(vscroll_indicator(u, *sc, k.fg, {})))
                    | grow(1, 1) | min_size(0, 0) | fill_width()).build();
        } else body = std::move(text_);
        body = (v(node(card((v(node(std::move(body)) | grow(1, 1) | min_size(0, 0)) | fill_both() | clip).build())) | grow(1, 1) | min_size(0, 0))
                | pad(12, 16) | grow(1, 1) | min_size(0, 0) | fill_width()).build();
    } else {
        // About: the logo, the name, what it is, where it lives
        const bool hot = u.hov("about-link");
        const std::string shown{website.substr(8)};
        Node label_ = hot ? Node(text_owned(shown) | font(L.ui_size) | fg(link_ink) | underline)
                          : Node(text_owned(shown) | font(L.ui_size) | fg(link_ink));
        Node link = (h(node(std::move(label_))) | pad(3, 8) | radius(L.r(6)) | bg(hot ? acc.fade(0.1f) : k.bg.fade(0.0f))).build();
        link.style().id = node_id("about-link");
        link.style().cursor = CursorShape::pointer;
        body = (v(node(logo(72)),
                  text<"ircpp"> | font(L.ui_size * 1.75f) | bold | fg(k.fg) | margin(8, 0, 0, 0),
                  h(text_owned(std::format("Version {}", version)) | font(small) | fg(dim)) | pad(2, 9) | radius(L.r(9))
                      | bg(k.fg.fade(0.07f)) | margin(2, 0, 0, 0),
                  text<"A fast, friendly IRC client."> | font(L.ui_size) | fg(k.fg) | wrap_text | text_center | margin(10, 0, 0, 0),
                  node(std::move(link)),
                  text<"\u00a9 2026 Ayush Bhat \u00b7 MIT License"> | font(small) | fg(dim) | wrap_text | text_center | margin(6, 0, 0, 0))
                | gap(3) | align(Align::center) | pad(6, 16) | fill_width()).build();
        body = (v(spacer(), node(std::move(body)), spacer()) | grow(1, 1) | min_size(0, 0) | fill_width()).build();
    }
    return (v(node(notebook_tabs(u, "about-tab", {"About", "Credits", "License"}, static_cast<std::size_t>(page))) | margin(14, 0, 0, 0),
              node(std::move(body)) | grow(1, 1) | min_size(0, 0),
              h(spacer(), node(button(u, "about-btn", "Close", {.is_default = true, .min_width = 88}, 2)))
                  | pad(0, 16, 14, 16) | fill_width())
            | fill_both() | bg(k.bg)).build();
}

}  // namespace ircpp::ui
