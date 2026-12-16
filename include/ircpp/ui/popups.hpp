#pragma once
// ircpp/popups.hpp — the right-click menus and the small transient things
//
//   url_menu        a link: the URL (greyed), Open Link in Browser / Connect,
//                   Copy Selected Link, then the URL handlers
//   chan_menu       a #channel in the text: Join / Focus, Part, Cycle, Autojoin
//   tab_menu        a tab or tree row: the name as a blue bold heading,
//                   Extra Alerts, Settings, Autojoin / Auto-Connect, Detach, Close
//   input_menu      the input box: spelling suggestions, the edit actions,
//                   Insert Attribute or Color Code
//   text_menu       empty chat text: copy / search / clear, then the main menu
//   tray_menu       the tray icon's menu
//   tooltip_at      a tooltip where the pointer is
//   url_preview     the image a link points at, in an arrowless popover above
//                   the pointer, at most 360px on its longest side
//   notification    a desktop notification banner
//   yes_no_dialog / get_int_dialog / file_chooser
//                   the generic prompts (fe_get_bool / fe_get_int /
//                   gtkutil_file_req)

#include "dialog.hpp"
#include "listview.hpp"
#include "menu.hpp"

#include <string>
#include <vector>

namespace ircpp::ui {

// ── menus ───────────────────────────────────────────────────────────────

/// A link's menu. URL handlers (urlhandlers.conf) follow the fixed items.
[[nodiscard]] inline std::vector<MenuEntry> url_menu(std::string_view url,
                                                     const std::vector<std::string>& handlers = {"Open Link in a new Firefox Window"}) {
    using E = MenuEntry;
    std::string shown{url};
    if (shown.size() >= 52) shown = shown.substr(0, 48) + "...";
    std::vector<E> m{E{E::item, std::move(shown), {}, false, false}, E::sep(),
                     E{E::item, url.starts_with("irc://") || url.starts_with("ircs://") ? "Connect" : "Open Link in Browser"},
                     E{E::item, "Copy Selected Link"}};
    for (const auto& h : handlers) m.push_back(E{E::item, h});
    return m;
}

/// A channel name's menu.
[[nodiscard]] inline std::vector<MenuEntry> chan_menu(std::string_view chan, bool joined, bool current, bool autojoin,
                                                      bool has_network = true) {
    using E = MenuEntry;
    std::vector<E> m{E{E::item, std::string{chan}, {}, false, false}, E::sep()};
    if (!joined) m.push_back(E{E::item, "Join Channel"});
    else {
        if (!current) m.push_back(E{E::item, "Focus Channel"});
        m.push_back(E{E::item, "Part Channel"});
        m.push_back(E{E::item, "Cycle Channel"});
    }
    if (has_network) m.push_back(E{E::check, "Autojoin Channel", {}, autojoin});
    return m;
}

/// Per-tab settings the tab menu toggles (chanopts; -1 follows the global pref).
struct TabOptions {
    bool notify = false, beep = false, tray = true, taskbar = true;
    bool log = false, scrollback = true, strip_colors = false, hide_joins = false;
    bool autojoin = false, autoconnect = false;
    int  level = 0;   ///< 0 as Settings say, 1 every message, 2 mentions only, 3 never
};

/// The tab menu's "Notify Me" choices, in core::Level's order.
inline constexpr std::array<std::string_view, 4> level_labels{"As in Settings", "About Every Message", "Only When Mentioned", "Never"};

enum class TabKind { channel, server, dialog, utility };

/// A tab's (or tree row's) menu: only things that do something.
[[nodiscard]] inline std::vector<MenuEntry> tab_menu(std::string_view name, TabKind kind, const TabOptions& o = {}) {
    using E = MenuEntry;
    const auto it = [](std::string l) { return E{E::item, std::move(l)}; };
    E head{E::item, name.empty() ? std::string{"<none>"} : std::string{name}};
    head.markup = E::heading;
    std::vector<E> m{std::move(head), E::sep()};
    const auto notify = [&] {
        std::vector<E> sub;
        for (std::size_t i = 0; i < level_labels.size(); ++i)
            sub.push_back(E{E::radio, std::string{level_labels[i]}, {}, o.level == static_cast<int>(i)});
        m.push_back(E{E::submenu, "Notify Me", {}, false, true, std::move(sub)});
    };
    switch (kind) {
        case TabKind::channel:
            m.push_back(it("Ban List\u2026"));
            m.push_back(E{E::check, "Join on Connect", {}, o.autojoin});
            notify();
            if (o.log) m.push_back(it("Open Log"));
            m.push_back(E::sep());
            m.push_back(it("Clear Text"));
            m.push_back(it("Leave Channel"));
            break;
        case TabKind::server:
            m.push_back(it("Channel List\u2026"));
            m.push_back(it("Friends\u2026"));
            m.push_back(it("Ignored Users\u2026"));
            m.push_back(it("Raw Log\u2026"));
            m.push_back(E::sep());
            m.push_back(E{E::check, "Connect on Startup", {}, o.autoconnect});
            m.push_back(it("Reconnect"));
            m.push_back(it("Disconnect"));
            m.push_back(E::sep());
            m.push_back(it("Close"));
            break;
        case TabKind::dialog:
            m.push_back(it("User Info (WhoIs)"));
            notify();
            if (o.log) m.push_back(it("Open Log"));
            m.push_back(it("Clear Text"));
            m.push_back(E::sep());
            m.push_back(it("Close"));
            break;
        case TabKind::utility:
            m.push_back(it("Close"));
            break;
    }
    return m;
}

/// "Insert Attribute or Color Code": the attributes in their own look, then
/// the 16 colours as swatches.
[[nodiscard]] inline MenuEntry attribute_menu() {
    using E = MenuEntry;
    const auto styled = [](std::string l, unsigned mk) { E e{E::item, std::move(l)}; e.markup = mk; return e; };
    const auto colours = [](int from) {
        std::vector<E> v;
        for (int i = from; i < from + 8; ++i) { E e{E::item, ""}; e.swatch = i; v.push_back(std::move(e)); }
        return v;
    };
    return E{E::submenu, "Insert Attribute or Color Code", {}, false, true,
             {styled("Bold", E::bold), styled("Underline", E::underline), styled("Italic", E::italic),
              styled("Strikethrough", E::strike), E{E::item, "Normal"},
              E{E::submenu, "Colors 0-7", {}, false, true, colours(0)},
              E{E::submenu, "Colors 8-15", {}, false, true, colours(8)}}};
}

/// The input box's menu. `word`: a misspelled word under the click (empty:
/// none), with its suggestions.
[[nodiscard]] inline std::vector<MenuEntry> input_menu(bool has_selection, std::string_view word = {},
                                                       const std::vector<std::string>& suggestions = {}) {
    using E = MenuEntry;
    std::vector<E> m;
    if (!word.empty()) {
        std::vector<E> sug;
        if (suggestions.empty()) { E none{E::item, "(no suggestions)", {}, false, false}; none.markup = E::italic; sug.push_back(none); }
        for (std::size_t i = 0; i < suggestions.size() && i < 10; ++i) sug.push_back(E{E::item, suggestions[i]});
        if (suggestions.size() > 10) {
            std::vector<E> more;
            for (std::size_t i = 10; i < suggestions.size(); ++i) more.push_back(E{E::item, suggestions[i]});
            sug.push_back(E::sep());
            sug.push_back(E{E::submenu, "More...", {}, false, true, std::move(more)});
        }
        sug.push_back(E::sep());
        sug.push_back(E{E::item, "Add \"" + std::string{word} + "\" to Dictionary"});
        sug.push_back(E{E::item, "Ignore All"});
        m.push_back(E{E::submenu, "Spelling Suggestions", {}, false, true, std::move(sug)});
        m.push_back(E::sep());
    }
    m.push_back(E{E::item, "Cu_t", {}, false, has_selection});
    m.push_back(E{E::item, "_Copy", {}, false, has_selection});
    m.push_back(E{E::item, "_Paste"});
    m.push_back(E{E::item, "_Delete", {}, false, has_selection});
    m.push_back(E::sep());
    m.push_back(E{E::item, "Select _All"});
    m.push_back(E{E::item, "Insert _Emoji"});
    m.push_back(E::sep());
    m.push_back(attribute_menu());
    return m;
}

/// Right-click on chat text that isn't a word: the text actions, then the
/// whole main menu, each menu a submenu.
[[nodiscard]] inline std::vector<MenuEntry> text_menu(const MenuState& s, bool has_selection, bool has_line = true) {
    using E = MenuEntry;
    const auto a = [&](std::string_view k) { return detail::acc(s, k); };
    std::vector<E> m{E{E::item, "_Copy", a("Ctrl+Shift+C"), false, has_selection}, E{E::item, "Copy _Line", {}, false, has_line},
                     E{E::item, "Select _All"}, E::sep(), E{E::item, "_Search Text\u2026", a("Ctrl+F")},
                     E{E::item, "C_lear Text"}, E{E::item, "Save Text\u2026"}, E::sep()};
    for (auto& menu : main_menu(s)) m.push_back(E{E::submenu, menu.title, {}, false, true, std::move(menu.items)});
    return m;
}

/// The reactions offered in a message's menu.
inline constexpr std::string_view quick_reactions[] = {"\U0001F44D", "\u2764\uFE0F", "\U0001F602", "\U0001F389", "\U0001F62E", "\U0001F440", "\u2705"};

/// Right-click on a message: what you can do with it (Reply and React where
/// the server carries tags, Delete for your own where it can delete), then
/// the text actions.
[[nodiscard]] inline std::vector<MenuEntry> message_menu(const MenuState& s, bool has_selection, bool on_message, bool can_reply,
                                                         bool can_delete, int fold = 0, bool from_someone = false, bool following = false) {
    using E = MenuEntry;
    const auto a = [&](std::string_view k) { return detail::acc(s, k); };
    std::vector<E> m;
    // a folded run of joins and parts: open it, or fold it back
    if (fold != 0) m.push_back(E{E::item, fold == 1 ? "Show _Details" : "Fold _Details"});
    if (on_message && can_reply) {
        m.push_back(E{E::item, "_Reply"});
        E r{E::submenu, "Re_act", {}, false, true, {}};
        for (std::string_view e : quick_reactions) r.sub.push_back(E{E::item, std::string{e}});
        m.push_back(std::move(r));
    }
    // IRC's own way to answer, and to pick one conversation out of the channel
    if (on_message && from_someone) {
        m.push_back(E{E::item, "Me_ntion"});
        m.push_back(E{E::item, "_Follow Conversation"});
    }
    if (following) m.push_back(E{E::item, "Stop F_ollowing", a("Esc")});
    if (on_message && fold == 0) m.push_back(E{E::item, "Copy _Message"});
    if (on_message && can_delete) m.push_back(E{E::item, "_Delete Message"});
    if (!m.empty()) m.push_back(E::sep());
    m.push_back(E{E::item, "_Copy", a("Ctrl+Shift+C"), false, has_selection});
    m.push_back(E{E::item, "Select _All"});
    m.push_back(E::sep());
    m.push_back(E{E::item, "_Find\u2026", a("Ctrl+F")});
    m.push_back(E{E::item, "C_lear Text"});
    return m;
}

/// The tray icon's menu.
[[nodiscard]] inline std::vector<MenuEntry> tray_menu(bool hidden, bool all_away = false, bool all_back = true,
                                                      bool chans = false, bool priv = true, bool hilight = true) {
    using E = MenuEntry;
    return {E{E::item, hidden ? "_Restore Window" : "_Hide Window"}, E::sep(),
            E{E::submenu, "_Blink on", {}, false, true,
              {E{E::check, "Channel Message", {}, chans}, E{E::check, "Private Message", {}, priv},
               E{E::check, "Highlighted Message", {}, hilight}}},
            E{E::submenu, "_Change status", {}, false, true,
              {E{E::item, "_Away", {}, false, !all_away}, E{E::item, "_Back", {}, false, !all_back}}},
            E::sep(), E{E::item, "_Preferences"}, E::sep(), E{E::item, "_Quit"}};
}

/// The tray icon's tooltip.
[[nodiscard]] inline std::string tray_tooltip(int networks, int channels) {
    if (networks == 0) return "Not connected. - ircpp";
    return "Connected to " + std::to_string(networks) + " networks and " + std::to_string(channels) + " channels - ircpp";
}

// ── tooltip, link preview, notification ─────────────────────────────────

/// A tooltip under the pointer (GTK puts it below, clamped into the window).
[[nodiscard]] inline Node tooltip_at(const Ui& u, std::string_view text_, Vec2 pointer) {
    const float w = std::min(u.advance(text_, u.L.ui_size, false) + 22.0f, 382.0f);
    const float x = std::clamp(pointer.x - w / 2, 4.0f, std::max(u.c.size.x - w - 4, 4.0f));
    const float y = pointer.y + 22 > u.c.size.y - 40 ? pointer.y - 34 : pointer.y + 22;
    return (node(tooltip(u, text_)) | absolute(x, y)).build();
}

/// The tooltip text the main window's gadgets show.
[[nodiscard]] inline std::string_view mode_tooltip(std::size_t i) {
    constexpr std::string_view t[] = {"Filter Colors", "No outside messages", "Topic Protection", "Invite Only",
                                      "Moderated", "Ban List", "", "", "Keyword", "User Limit"};
    return i < std::size(t) ? t[i] : std::string_view{};
}

struct PreviewImage {
    float width = 640, height = 427;   ///< the image's own size
    Rgb sky = hex(0x5b9bd5), ground = hex(0x4f7a3a), sun = hex(0xf6d55c);
};

/// The link preview: a picture fitted into 360px (never scaled up) in a
/// popover with a 1px @borders edge, its bottom centre just above `pointer`.
[[nodiscard]] inline Node url_preview(const Ui& u, const PreviewImage& img, Vec2 pointer) {
    const float k = std::min({1.0f, 360.0f / img.width, 360.0f / img.height});
    const float w = std::round(img.width * k), hgt = std::round(img.height * k);
    // no image decoding here: the picture is drawn (a landscape) at its size
    Node pic = (z(box() | size(w, hgt) | linear_gradient(img.sky, mix(img.sky, colors::white, 0.4f)),
                  box() | size(w * 0.18f, w * 0.18f) | pill | bg(img.sun) | absolute(w * 0.68f, hgt * 0.14f),
                  box() | size(w * 1.2f, hgt * 0.7f) | radius(w * 0.5f) | bg(mix(img.ground, colors::white, 0.15f))
                        | absolute(-w * 0.35f, hgt * 0.55f),
                  box() | size(w, hgt * 0.32f) | bg(img.ground) | absolute(0, hgt * 0.68f))
                | size(w, hgt) | clip).build();
    const float pw = w + 2 * 7, ph = hgt + 2 * 7;   // popover contents padding
    const float x = std::clamp(pointer.x - pw / 2, 2.0f, std::max(u.c.size.x - pw - 2, 2.0f));
    const float y = std::max(pointer.y - ph - 6, 2.0f);
    return (node(std::move(pic)) | pad(6) | bg(u.L.ui.bg) | border(1, u.L.ui.borders) | radius(6)
            | shadow(12, colors::black.fade(0.25f), {0, 2}) | absolute(x, y)).build();
}

/// A desktop notification banner (GNOME / macOS draw their own; this is the
/// same content in the same arrangement): the app icon, the title in bold,
/// the message with colours stripped.
[[nodiscard]] inline Node notification(const Ui& u, std::string_view title, std::string_view body, std::string_view when = "now") {
    const Look& L = u.L;
    const Rgb card = L.dark ? hex(0x303030) : hex(0xfafafa);
    Node icon = (z(box() | size(32, 24) | radius(7) | linear_gradient(hex(0x5acaf1), hex(0x3d8ee6)),
                   h(text<"#"> | glyph_size(15) | bold | fg(colors::white)) | center | size(32, 24) | absolute(0, 0))
                 | size(32, 32)).build();
    return (h(node(std::move(icon)),
              v(h(text<"ircpp"> | font(L.ui_size * 0.85f) | fg(L.ui.dim), spacer(),
                  text_owned(std::string{when}) | font(L.ui_size * 0.85f) | fg(L.ui.dim)) | fill_width(),
                text_owned(std::string{title}) | font(L.ui_size) | bold | fg(L.ui.fg) | wrap_text,
                text_owned(strip_irc(body)) | font(L.ui_size) | fg(L.ui.fg) | wrap_text)
                  | gap(2) | grow(1, 1) | min_size(0, 0))
            | gap(12) | pad(12, 14) | width(360) | radius(12) | bg(card) | border(1, L.ui.borders)
            | shadow(18, colors::black.fade(0.22f), {0, 4})).build();
}

/// A notification's title, as the alert that raised it words it.
[[nodiscard]] inline std::string notification_title(std::string_view kind, std::string_view nick, std::string_view where) {
    const std::string tail = std::string{nick} + " (" + std::string{where} + ")";
    if (kind == "hilight") return "Highlighted message from: " + tail;
    if (kind == "channel") return "Channel message from: " + tail;
    if (kind == "private") return "Private message from: " + tail;
    if (kind == "notice") return "Notice from: " + tail;
    if (kind == "invite") return "Invited to channel by: " + tail;
    return "File offer from: " + tail;
}

// ── prompts ─────────────────────────────────────────────────────────────

/// fe_get_bool: the prompt, then _No / _Yes (the default).
[[nodiscard]] inline Node yes_no_dialog(const Ui& u, std::string_view id, std::string_view prompt) {
    Node body = (h(label(u, prompt) | wrap_text) | pad(6) | fill_width()).build();
    return dialog_shell(u, id, std::move(body), {{"_No"}, {"_Yes", true}});
}

/// fe_get_int: the label and a spin button (0..1024) side by side.
[[nodiscard]] inline Node get_int_dialog(const Ui& u, std::string_view id, std::string_view prompt, int value) {
    Node body = (h(label(u, prompt) | grow(), node(spin(u, id, std::to_string(value), true, 100)) | grow())
                 | gap(6) | align(Align::center) | pad(6) | fill_width()).build();
    return dialog_shell(u, id, std::move(body), {{"_Cancel"}, {"_OK", true}});
}

// ── the file chooser ────────────────────────────────────────────────────

struct FileEntry {
    std::string name, size, modified;
    bool folder = false;
};

struct FileChooserState {
    std::string title = "Select a Plugin or Script to load";
    bool save = false;                    ///< FRF_WRITE: a Name entry, Save
    bool folder = false;                  ///< select a folder: Select
    std::string name;                     ///< the file name typed (save)
    std::vector<std::string> path{"ayush", ".config", "ircpp"};
    std::vector<FileEntry> files;
    int selected = -1;
    int place = 1;                        ///< the sidebar row that's current
    std::string filter;                   ///< "*.py;*.lua" / "audio/*": the filter's name
    ScrollState scroll{};          ///< the list's; the state must live in the model
};

/// GtkFileChooserDialog: a header bar with Cancel and Open/Save/Select, the
/// places sidebar, the path bar and the file list (Name, Size, Modified).
[[nodiscard]] inline Node file_chooser(const Ui& u, const FileChooserState& s) {
    const Look& L = u.L;
    const Chrome& k = L.ui;
    const std::string act = s.save ? "_Save" : s.folder ? "_Select" : "_Open";
    Node bar = (h(node(button(u, "fc-btn", "_Cancel", {.min_width = 70}, 0)), spacer(),
                  text_owned(s.title) | font(L.ui_size) | bold | fg(k.fg), spacer(),
                  node(button(u, "fc-btn", act, {.is_default = true, .sensitive = !s.save || !s.name.empty() || s.selected >= 0,
                                                 .min_width = 70}, 1)))
                | gap(6) | align(Align::center) | pad(6) | fill_width() | bg(mix(k.bg, k.fg, 0.04f))).build();
    // the sidebar
    const char* places[] = {"Recent", "Home", "Desktop", "Documents", "Downloads", "Music", "Pictures", "Videos", "Trash"};
    const char* glyphs[] = {"\u25F7", "\u2302", "\u25A3", "\u25A4", "\u2193", "\u266A", "\u25A8", "\u25B6", "\u2716"};
    std::vector<Node> side;
    for (std::size_t i = 0; i < std::size(places); ++i) {
        const bool on = static_cast<int>(i) == s.place;
        if (i == std::size(places) - 1) side.push_back((node(hline(k.borders)) | margin(4, 0)).build());
        Node r = (h(text_owned(glyphs[i]) | glyph_size(13) | fg(on ? k.selected_fg : k.fg.fade(0.75f)) | width(18),
                    label_c(u, places[i], on ? k.selected_fg : k.fg))
                  | gap(8) | align(Align::center) | pad(6, 10) | fill_width()
                  | bg(on ? k.selected_bg : u.hov("fc-place", i) ? k.fg.fade(0.06f) : k.bg.fade(0.0f))).build();
        r.style().id = node_id("fc-place", i);
        side.push_back(std::move(r));
    }
    Node sidebar = (v_list(std::move(side)) | width(170) | fill_height() | pad(6, 0) | bg(mix(k.bg, k.fg, 0.03f))).build();
    // the path bar: a button per folder, the last one current
    std::vector<Node> crumbs;
    crumbs.push_back(button(u, "fc-path", "", {.pad_x = 6, .icon = Node(text<"\u2302"> | glyph_size(13) | fg(k.fg))}, 0));
    for (std::size_t i = 0; i < s.path.size(); ++i)
        crumbs.push_back(button(u, "fc-path", s.path[i], {.checked = i + 1 == s.path.size(), .pad_x = 6}, i + 1));
    std::vector<Node> top;
    if (s.save)
        top.push_back((h(label(u, "_Name:"), node(entry(u, "fc-name", s.name, {.focused = true, .width = 280})))
                       | gap(8) | align(Align::center) | center | fill_width() | pad(6, 0)).build());
    top.push_back((h_list(std::move(crumbs), 0) | align(Align::center)).build());
    ListState ls;
    for (const FileEntry& f : s.files) ls.rows.push_back({(f.folder ? "\u25B8 " : "   ") + f.name, f.size, f.modified});
    if (s.selected >= 0) ls.selected = {s.selected};
    ls.sort_column = 0;
    ls.scroll = &s.scroll;
    Node files = list_view(u, "fc-list", "fc-head", {{"Name", 0, true}, {"Size", 80, false, true}, {"Modified", 110}}, ls);
    std::vector<Node> main_col;
    for (Node& t : top) main_col.push_back(std::move(t));
    main_col.push_back((node(std::move(files)) | grow(1, 1) | min_size(0, 0)).build());
    if (!s.filter.empty())
        main_col.push_back((h(spacer(), node(combo(u, "fc-filter", s.filter, true, 200)))).build());
    Node right = (v_list(std::move(main_col), 6) | pad(6) | grow(1, 1) | min_size(0, 0) | fill_height()).build();
    return (v(node(std::move(bar)), node(hline(k.borders)),
              h(node(std::move(sidebar)), node(vline(k.borders)), node(std::move(right))) | grow(1, 1) | min_size(0, 0))
            | fill_both() | bg(k.bg)).build();
}

}  // namespace ircpp::ui
