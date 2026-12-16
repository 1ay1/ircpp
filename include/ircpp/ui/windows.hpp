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
    if (which == "main") return {640, 400};
    if (which == "network-list") return {340, 500};
    if (which == "network-edit") return {440, 600};
    if (which == "preferences") return {740, 600};
    if (which == "channel-list") return {640, 480};
    if (which == "ban-list") return {700, 300};
    if (which == "file-transfers") return {700, 280};
    if (which == "dcc-chat") return {550, 180};
    if (which == "about") return {340, 280};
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
    if (which == "network-list") return {320, 490};
    if (which == "network-edit") return {400, 600};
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

// ── Preferences ─────────────────────────────────────────────────────────

struct Setting {
    enum Kind { header, toggle, toggle_right, spin, entry_, file, combo_, note, alert_row, swatches } kind = toggle;
    std::string label;
    std::string value;        ///< "1"/"0" for toggles; the text / number / chosen item otherwise
    std::string unit;         ///< spin: "%", "lines.", ...
    bool sensitive = true;
};

/// The category tree: (group, pages).
[[nodiscard]] inline const std::vector<std::pair<std::string, std::vector<std::string>>>& pref_categories() {
    static const std::vector<std::pair<std::string, std::vector<std::string>>> c{
        {"Interface", {"Appearance", "Input box", "User list", "Channel switcher", "Colors"}},
        {"Chatting", {"General", "Alerts", "Sounds", "Logging", "Advanced"}},
        {"Network", {"Network setup", "File transfers", "Identd"}},
    };
    return c;
}

/// Every settings page, with its defaults.
[[nodiscard]] inline std::vector<Setting> pref_page(std::string_view page, bool mac = false) {
    using S = Setting;
    const auto H = [](std::string l) { return S{S::header, std::move(l)}; };
    const auto T = [](std::string l, bool on) { return S{S::toggle, std::move(l), on ? "1" : "0"}; };
    const auto TR = [](std::string l, bool on) { return S{S::toggle_right, std::move(l), on ? "1" : "0"}; };
    const auto N = [](std::string l, std::string v, std::string unit = {}) { return S{S::spin, std::move(l), std::move(v), std::move(unit)}; };
    const auto E = [](std::string l, std::string v) { return S{S::entry_, std::move(l), std::move(v)}; };
    const auto F = [](std::string l, std::string v) { return S{S::file, std::move(l), std::move(v)}; };
    const auto C = [](std::string l, std::string v) { return S{S::combo_, std::move(l), std::move(v)}; };
    const auto I = [](std::string l) { return S{S::note, std::move(l)}; };
    if (page == "Appearance") return {
        H("General"), F("Font:", mac ? "Menlo 13" : "Monospace 9"),
        H("Text Box"), T("Colored nick names", true), TR("Indent nick names", true), T("Show marker line", true),
        T("Show day separators", true), F("Background image:", ""), N("Text zoom:", "100", "%"),
        H("Reading"), T("Jump to latest button", true), TR(mac ? "Zoom with \u2318+wheel and \u2318=/-/0" : "Zoom with Ctrl+wheel and Ctrl+=/-/0", true),
        H("Window"), N("Window opacity:", "255"),
        H("Timestamps"), T("Enable timestamps", true), E("Timestamp format:", "%H:%M "),
        H("Title Bar"), T("Show channel modes", false), TR("Show number of users", false), T("Show nickname", true)};
    if (page == "Input box") return {
        H("Input Box"), T("Use the text box font and colors", true), T("Render colors and attributes", true),
        C("Cursor:", "Line"), T("Blinking cursor", true), T("Show nick box", true), T("Show user mode icon in nick box", true),
        N("Ask before sending a paste of more than:", "5", "lines."), T("Show commands and their usage while typing /", true),
        T("Show who is typing", false), T("Also say in the chat when someone starts and stops typing", false),
        T("Let others see when I'm typing", false), T("Show what replies answer", false),
        T("Messages of several lines (Shift+Enter)", false), T("Spell checking", true),
        E("Dictionaries to use:", "en_US"), I("Use language codes. Separate multiple entries with commas."),
        H("Nick Completion"), E("Nick completion suffix:", ","), C("Nick completion sorted:", "A-Z"),
        N("Nick completion amount:", "5", "nicks.")};
    if (page == "User list") return {
        H("User List"), T("Show hostnames in user list", false), T("Use the Text box font and colors", true),
        T("Show icons for user modes", true), T("Color nicknames in userlist", true), T("Show user count in channels", true),
        C("User list sorted by:", "A-Z, ops first"), C("Show user list at:", "Right (upper)"),
        H("Away Tracking"), T("Track the away status of users and mark them in a different color", true),
        N("On channels smaller than:", "300"),
        H("Action Upon Double Click"), E("Execute command:", "QUERY %s"),
        H("Extra Gadgets"), C("Lag meter:", "Graphical"), C("Throttle meter:", "Graphical")};
    if (page == "Channel switcher") return {
        H("Channel Switcher"), C("Switcher type:", "Tree"), T("Open an extra tab for server messages", true),
        T("Open a new tab when you receive a private message", true), T("Sort tabs in alphabetical order", true),
        T("Show icons in the channel tree", true), T("Show dotted lines in the channel tree", false),
        T("Scroll mouse-wheel to change tabs", false), T("Middle click to close tab", true), T("Smaller text", false),
        C("Focus new tabs:", "Only requested tabs"), C("Placement of notices:", "Automatic"),
        C("Show channel switcher at:", "Left (upper)"), N("Shorten tab labels to:", "20", "letters."),
        T("Show the number of unread messages on tabs", true),
        H("Tabs or Windows"), C("Open channels in:", "Tabs"), C("Open dialogs in:", "Tabs"), C("Open utilities in:", "Windows")};
    if (page == "Colors") return {H("Text Colors"), S{S::swatches}};
    if (page == "General") return {
        H("Default Messages"), E("Quit:", "Leaving"), E("Leave channel:", "Leaving"), E("Away:", "I'm busy"),
        H("Away"), T("Show away once", true), T("Automatically unmark away", false),
        H("Miscellaneous"), T("Display MODEs in raw form", false), T("WHOIS on notify", false),
        T("Hide join and part messages", false), N("Only show joins and parts of people who spoke in the last:", "0", "minutes."),
        T("Group joins and parts into one line", false), T("Hide nick change messages", false)};
    if (page == "Alerts") return {
        S{S::alert_row, ""}, S{S::alert_row, "Show notifications on:", "011"}, S{S::alert_row, "Blink tray icon on:", "011"},
        S{S::alert_row, "Blink task bar on:", "011"}, S{S::alert_row, "Make a beep sound on:", "000"},
        T("Omit alerts when marked as being away", true), T("Omit alerts while the window is focused", true),
        H("Tray Behavior"), T("Enable system tray icon", true), T("Minimize to tray", false), T("Close to tray", false),
        T("Automatically mark away/back", false), T("Only show notifications when hidden or iconified", false),
        H("Highlighted Messages"), I("Highlighted messages are ones where your nickname is mentioned, but also:"),
        E("Extra words to highlight:", ""), E("Nick names not to highlight:", ""), E("Nick names to always highlight:", ""),
        I("Separate multiple words with commas.\nWildcards are accepted.")};
    if (page == "Logging") return {
        H("Logging"), T("Display scrollback from previous session", true), N("Scrollback lines:", "500"),
        T("Enable logging of conversations to disk", false), E("Log filename:", "%n/%c.log"),
        I("%s=Server %c=Channel %n=Network."),
        H("Timestamps"), T("Insert timestamps in logs", true), E("Log timestamp format:", "%b %d %H:%M:%S"),
        I("See the strftime manpage for details."),
        H("URLs"), T("Enable logging of URLs to disk", false), T("Enable URL grabber", true),
        N("Maximum number of URLs to grab:", "500"), T("Preview image links on hover", false)};
    if (page == "Advanced") return {
        H("Auto Copy Behavior"), T("Automatically copy selected text", false), T("Automatically include timestamps", false),
        T("Automatically include color information", false),
        H("Miscellaneous"), E("Real name:", "ircpp"), T("Display lists in compact mode", false),
        T("Use server time if supported", true), T("Get missed messages from the server on join", true),
        T("Automatically reconnect to servers on disconnect", true), N("Auto reconnect delay:", "10"),
        N("Auto join delay:", "0"), C("Ban Type:", "*!*@*.host")};
    if (page == "Network setup") return {
        H("Your Address"), E("Bind to:", ""), I("Only useful for computers with multiple addresses."),
        H("File Transfers"), T("Get my address from the IRC server", false), E("DCC IP address:", ""),
        N("First DCC listen port:", "0"), N("Last DCC listen port:", "0"), I("Leave ports at zero for full range."),
        H("Proxy Server"), E("Hostname:", ""), N("Port:", "0"), C("Type:", "(Disabled)"), C("Use proxy for:", "All connections"),
        H("Proxy Authentication"), T("Use authentication (HTTP or SOCKS5 only)", false),
        S{S::entry_, "Username:", "", {}, false}, S{S::entry_, "Password:", "", {}, false}};
    if (page == "File transfers") return {
        H("Files and Directories"), C("Auto accept file offers:", "Ask for confirmation"),
        F("Download files to:", "~/Downloads"), F("Move completed files to:", ""), T("Save nick name in filenames", false),
        H("Auto Open DCC Windows"), T("Send window", true), T("Receive window", false), T("Chat window", true),
        H("Maximum File Transfer Speeds (Byte per Second)"), N("One upload:", "0"), N("One download:", "0"),
        N("All uploads combined:", "0"), N("All downloads combined:", "0")};
    if (page == "Identd") return {H("Identd Server"), T("Enabled", false), N("Port:", "113")};
    if (page == "Sounds") return {H("Sounds")};
    return {};
}

/// The choices a Preferences combo box steps through (its first is the default).
[[nodiscard]] inline std::vector<std::string> pref_choices(std::string_view label) {
    if (label == "Cursor:") return {"Line", "Block", "Underline"};
    if (label == "Nick completion sorted:") return {"A-Z", "Last-spoke order"};
    if (label == "User list sorted by:") return {"A-Z, ops first", "A-Z", "Z-A, ops last", "Z-A", "Unsorted"};
    if (label == "Show user list at:") return {"Right (upper)", "Right (lower)", "Left (upper)", "Left (lower)"};
    if (label == "Lag meter:" || label == "Throttle meter:") return {"Graphical", "Off", "Text", "Both"};
    if (label == "Switcher type:") return {"Tree", "Tabs"};
    if (label == "Focus new tabs:") return {"Only requested tabs", "Always", "Never"};
    if (label == "Placement of notices:") return {"Automatic", "In an extra tab", "In the server tab"};
    if (label == "Show channel switcher at:") return {"Left (upper)", "Left (lower)", "Right (upper)", "Right (lower)", "Top", "Bottom", "Hidden"};
    if (label == "Open channels in:" || label == "Open dialogs in:" || label == "Open utilities in:") return {"Tabs", "Windows"};
    if (label == "Ban Type:") return {"*!*@*.host", "*!*@domain", "*!*user@*.host", "*!*user@domain"};
    if (label == "Type:") return {"(Disabled)", "Wingate", "SOCKS4", "SOCKS5", "HTTP"};
    if (label == "Use proxy for:") return {"All connections", "IRC server only", "DCC only"};
    if (label == "Auto accept file offers:") return {"Ask for confirmation", "Browse for save folder every time", "Save without interaction"};
    return {};
}

/// The saved value of a setting: "Page/Label" in `values`, else its default.
[[nodiscard]] inline std::string pref_key(std::string_view page, std::string_view label) {
    return std::string{page} + "/" + std::string{label};
}

/// A page's rows with the saved values laid over the defaults.
[[nodiscard]] inline std::vector<Setting> pref_rows(std::string_view page, const std::vector<std::pair<std::string, std::string>>& values,
                                                   bool mac = false) {
    std::vector<Setting> rows = pref_page(page, mac);
    for (Setting& r : rows) {
        if (r.kind == Setting::header || r.kind == Setting::note || r.label.empty()) continue;
        const std::string k = pref_key(page, r.label);
        for (const auto& [key, v] : values) if (key == k) r.value = v;
    }
    return rows;
}

/// The entry with the caret on a settings page, and where its caret is.
struct PrefEdit {
    int row = -1;                       ///< -1: none
    int caret = -1, anchor = -1;
    std::vector<float>* xs = nullptr;   ///< written: its caret positions
};

namespace detail {

/// The colour page's swatches.
[[nodiscard]] inline Node color_page(const Ui& u) {
    const Look& L = u.L;
    const auto swatch = [&](int i, bool number) {
        const Rgb c = L.pal[i];
        const bool light = luminance(c.to<Linear>()) >= 0.6f;
        Node s = number ? Node(text_owned(std::to_string(i)) | font(L.ui_size * 0.7f) | fg(light ? colors::black : colors::white))
                        : gap_box(0, 0);
        return (node(std::move(s)) | center | size(18, 18) | bg(c) | border(1, L.ui.borders)).build();
    };
    const auto row16 = [&](std::string_view lbl, int from) {
        std::vector<Node> k;
        k.push_back(Node(label(u, lbl) | width(110)));
        for (int i = from; i < from + 16; ++i) k.push_back(swatch(i, true));
        return h_list(std::move(k), 3).build();
    };
    const auto pair = [&](std::string_view a, int ia, std::string_view b, int ib) {
        return (h(label(u, a) | width(110), node(swatch(ia, false)), strut(40), label(u, b) | width(110), node(swatch(ib, false)))
                | gap(3) | align(Align::center)).build();
    };
    return (v(h(label(u, "Color _scheme:"), node(combo(u, "pref-scheme", "ircpp (light/dark)", true, 260)),
                node(check(u, "pref-allschemes", false, "_All schemes"))) | gap(6) | align(Align::center) | pad(6),
              heading(u, "Text Colors"), node(row16("mIRC colors:", 0)), node(row16("Local colors:", 16)),
              node(pair("Foreground:", COL_FG, "Background:", COL_BG)),
              heading(u, "Selected Text") | margin(10, 0, 0, 0), node(pair("Foreground:", COL_MARK_FG, "Background:", COL_MARK_BG)),
              heading(u, "Interface Colors") | margin(10, 0, 0, 0),
              node(pair("New data:", COL_NEW_DATA, "Marker line:", COL_MARKER)),
              node(pair("New message:", COL_NEW_MSG, "Away user:", COL_AWAY)),
              node(pair("Highlight:", COL_HILIGHT, "Spell checker:", COL_SPELL)),
              heading(u, "Color Stripping") | margin(10, 0, 0, 0),
              node(check(u, "pref-strip", false, "Messages", true, 0)), node(check(u, "pref-strip", false, "Scrollback", true, 1)),
              node(check(u, "pref-strip", false, "Topic", true, 2)))
            | gap(2) | pad(6)).build();
}

}  // namespace detail

/// One settings page: its big bold title and the grid of rows.
[[nodiscard]] inline Node pref_page_view(const Ui& u, std::string_view title, const std::vector<Setting>& rows, const PrefEdit& ed = {}) {
    const Look& L = u.L;
    std::vector<Node> out;
    out.push_back((h(text_owned(std::string{title}) | font(L.ui_size * 1.2f) | bold | fg(L.ui.fg)) | margin(2, 1)).build());
    const float label_w = 230;
    const auto entry_opts = [&](const Setting& r, std::size_t i) {
        EntryOpts o{.sensitive = r.sensitive};
        if (static_cast<int>(i) != ed.row) return o;
        o.focused = true;
        o.caret = ed.caret;
        o.xs = ed.xs;
        if (ed.anchor >= 0) { o.sel_from = ed.anchor; o.sel_to = ed.caret < 0 ? static_cast<int>(r.value.size()) : ed.caret; }
        return o;
    };
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const Setting& r = rows[i];
        const Rgb ink = r.sensitive ? L.ui.fg : L.ui.dim;
        switch (r.kind) {
            case Setting::header:
                out.push_back((node(Node(heading(u, r.label))) | margin(i == 0 ? 0.0f : 12.0f, 0, 5, 0)).build());
                break;
            case Setting::toggle:
            case Setting::toggle_right:
                out.push_back((node(check(u, "pref", r.value == "1", r.label, r.sensitive, i)) | margin(0, 0, 0, 12)).build());
                break;
            case Setting::spin: {
                const bool scale = r.label == "Window opacity:";
                Node w = scale ? (z(box() | size(200, 4) | radius(2) | bg(L.ui.fg.fade(0.15f)) | margin(10, 0, 0, 0),
                                    box() | size(14, 14) | pill | bg(L.ui.base) | border(1, L.ui.borders) | absolute(186, 5))
                                  | size(200, 24)).build()
                               : (node(spin(u, "pref", r.value, r.sensitive, i)) | width(110)).build();
                out.push_back((h(label_c(u, r.label, ink) | width(label_w), node(std::move(w)),
                                 label_c(u, scale ? r.value : r.unit, ink) | margin(0, 0, 0, 6))
                               | align(Align::center) | margin(0, 0, 0, 12)).build());
                break;
            }
            case Setting::entry_:
                out.push_back((h(label_c(u, r.label, ink) | width(label_w), node(entry(u, "pref", r.value, entry_opts(r, i), i)))
                               | align(Align::center) | margin(0, 0, 0, 12) | fill_width()).build());
                break;
            case Setting::file:
                out.push_back((h(label_c(u, r.label, ink) | width(label_w), node(entry(u, "pref", r.value, entry_opts(r, i), i)),
                                 node(button(u, "pref-browse", "Browse\u2026", {}, i)))
                               | gap(3) | align(Align::center) | margin(0, 0, 0, 12) | fill_width()).build());
                break;
            case Setting::combo_:
                out.push_back((h(label_c(u, r.label, ink) | width(label_w), node(combo(u, "pref", r.value, r.sensitive, 0, i)))
                               | align(Align::center) | margin(0, 0, 0, 12)).build());
                break;
            case Setting::note:
                out.push_back((node(Node(note(u, r.label))) | margin(0, 0, 0, label_w + 12)).build());
                break;
            case Setting::alert_row: {
                std::vector<Node> k;
                k.push_back(Node(label_c(u, r.label, ink) | width(label_w)));
                if (r.label.empty()) {
                    for (const char* t : {"Channel Message", "Private Message", "Highlighted Message"})
                        k.push_back(Node(text_owned(t) | font(L.ui_size * 0.833f) | bold | fg(L.ui.fg) | width(120)));
                } else {
                    for (std::size_t j = 0; j < 3; ++j) {
                        const std::size_t id = i * 3 + j;
                        Node c = (h(node(check_box(u, j < r.value.size() && r.value[j] == '1', u.hov("pref-alert", id), true, false)))
                                  | width(120) | center).build();
                        c.style().id = node_id("pref-alert", id);
                        c.style().cursor = CursorShape::arrow;
                        k.push_back(std::move(c));
                    }
                }
                out.push_back((h_list(std::move(k)) | align(Align::center) | margin(0, 0, 4, 12)).build());
                break;
            }
            case Setting::swatches:
                out.push_back(detail::color_page(u));
                break;
        }
    }
    return (v_list(std::move(out), 2) | pad(6, 10, 6, 6) | fill_width()).build();
}

struct PrefsState {
    std::string page = "Appearance";
    std::string note = "Changes are applied and saved as you make them.";
    SoundsState sounds{};
    std::vector<std::pair<std::string, std::string>> values;   ///< "Page/Label" = value: what differs from the defaults
    PrefEdit edit{};
    ScrollState scroll{};      ///< the page's; the state must live in the model
};

[[nodiscard]] inline Node preferences(const Ui& u, const PrefsState& s, bool mac = false) {
    const Look& L = u.L;
    // the category tree: headings can't be selected; pages indented under them
    std::vector<Node> tree;
    tree.push_back((h(text<"Categories"> | font(L.ui_size) | bold | fg(L.ui.fg)) | pad(4, 6, 5, 6) | fill_width()).build());
    tree.push_back(hline(L.ui.fg.fade(0.18f)));
    std::size_t idx = 0;
    for (const auto& [group, pages] : pref_categories()) {
        tree.push_back((h(node(arrow_icon('d', L.ui.fg.fade(0.7f), 16)), label(u, group)) | gap(2) | align(Align::center)
                        | pad(4, 6, 3, 2)).build());
        for (const auto& p : pages) {
            const bool sel = p == s.page;
            Node r = (h(label_c(u, p, sel ? L.ui.selected_fg : L.ui.text)) | align(Align::center) | pad(4, 6, 3, 37)
                      | fill_width() | bg(sel ? L.ui.selected_bg : u.hov("pref-cat", idx) ? L.ui.fg.fade(0.06f) : L.ui.base.fade(0.0f))).build();
            r.style().id = node_id("pref-cat", idx);
            tree.push_back(std::move(r));
            ++idx;
        }
    }
    Node cats = frame(u, (v_list(std::move(tree)) | width(170) | fill_height() | bg(L.ui.base)).build());
    Node scrolled = (v(node(pref_page_view(u, s.page, pref_rows(s.page, s.values, mac), s.edit)) | min_size(0, 0)) | align(Align::start)
                     | scroll(s.scroll) | grow(1, 1) | min_size(0, 0) | clip).build();
    scrolled.style().id = node_id("pref-area");
    Node page = s.page == "Sounds"
        ? frame(u, (v(h(text<"Sounds"> | font(L.ui_size * 1.2f) | bold | fg(L.ui.fg)) | margin(8, 7, 0, 7),
                      node(sounds_page(u, s.sounds)) | grow(1, 1) | min_size(0, 0)) | fill_both() | bg(L.ui.bg)).build())
        : frame(u, (h(node(std::move(scrolled)),
                      node(s.scroll.scrollable_y() ? vscrollbar(u, s.scroll, L.ui.fg, L.ui.bg, "pref-sb") : Node(gap_box(0, 0))))
                    | align(Align::stretch) | fill_both() | bg(L.ui.bg)).build());
    return (v(h(node(std::move(cats)), node(std::move(page)) | grow(1, 1) | min_size(0, 0)) | gap(4) | grow(1, 1) | min_size(0, 0),
              h(dim_label(u, s.note) | grow(), node(button(u, "pref-close", "_Close", {.is_default = true, .min_width = 85})))
                  | gap(8) | align(Align::center))
            | gap(5) | pad(6) | fill_both() | bg(L.ui.bg)).build();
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

/// The About box: the logo, the name, what it is, where it lives.
/// The link is "about-link"; the buttons are "about-btn" 0..2.
[[nodiscard]] inline Node about(const Ui& u, std::string_view version = "0.1.0") {
    const Look& L = u.L;
    const Rgb dim = L.ui.fg.fade(0.62f);
    const bool hot = u.hov("about-link");
    const Rgb acc = L.ui.selected_bg;
    const Rgb link_ink = L.dark ? (luma(acc) > 0.45f ? acc : shade(acc, 1.3f)) : (luma(acc) > 0.4f ? shade(acc, 0.7f) : acc);
    // the link: the accent, underlined under the pointer (a hand over it)
    const std::string shown{website.substr(8)};
    Node label_ = hot ? Node(text_owned(shown) | font(L.ui_size) | fg(link_ink) | underline)
                      : Node(text_owned(shown) | font(L.ui_size) | fg(link_ink));
    Node link = (h(node(std::move(label_))) | pad(2, 4)).build();
    link.style().id = node_id("about-link");
    link.style().cursor = CursorShape::pointer;
    Node head = (v(node(logo(64)),
                   text<"ircpp"> | font(L.ui_size * 1.6f) | bold | fg(L.ui.fg) | margin(6, 0, 0, 0),
                   text_owned(std::format("version {}", version)) | font(L.ui_size * 0.9f) | fg(dim),
                   text<"An IRC client in C++, drawn with mayag."> | font(L.ui_size) | fg(L.ui.fg) | wrap_text | text_center
                       | margin(8, 0, 0, 0),
                   node(std::move(link)),
                   text<"\u00a9 2026 Ayush Bhat \u00b7 MIT License"> | font(L.ui_size * 0.85f) | fg(dim) | wrap_text | text_center)
                 | gap(2) | align(Align::center) | pad(10, 12, 10, 12) | fill_width()).build();
    return (v(spacer(), node(std::move(head)), spacer(),
              node(hline(L.ui.fg.fade(0.14f))),
              h(node(button(u, "about-btn", "C_redits", {.min_width = 80}, 0)), node(button(u, "about-btn", "_License", {.min_width = 80}, 1)),
                spacer(), node(button(u, "about-btn", "_Close", {.is_default = true, .min_width = 80}, 2)))
                  | gap(6) | pad(8) | fill_width() | align(Align::center))
            | fill_both() | bg(L.ui.bg)).build();
}

}  // namespace ircpp::ui
