#pragma once
// ircpp/look.hpp — the window chrome around the chat
//
// Two halves:
//
//   * the WINDOW colours: named after GTK's theme colours (@theme_bg_color,
//     @borders, @theme_selected_bg_color ...), Adwaita's values, drawn in
//     the square, slightly gradient GTK2-era style;
//   * the TEXT colours: the palette (palette.hpp), used by the chat box
//     and, with gui_ulist_style / gui_input_style on (the default), by the
//     channel tree, the user list and the input box.
//
// Plus the handful of prefs that change looks (named after the classic
// gui_* / text_* settings, so a config can map onto them).

#include "palette.hpp"

#include <mayag/mayag.hpp>

#include <string>

namespace ircpp::ui {

using namespace mayag;
using namespace mayag::dsl;

/// GTK theme colours, by their GTK CSS names
struct Chrome {
    Rgb bg;          ///< @theme_bg_color: windows, dialogs, the menu bar
    Rgb fg;          ///< @theme_fg_color
    Rgb base;        ///< @theme_base_color: entries, lists, menus
    Rgb text;        ///< @theme_text_color
    Rgb selected_bg; ///< @theme_selected_bg_color: the accent
    Rgb selected_fg; ///< @theme_selected_fg_color
    Rgb borders;     ///< @borders
    Rgb dim;         ///< @insensitive_fg_color, .dim-label
    Rgb destructive; ///< classic_css .destructive-action #c01c28
    Rgb throttle;    ///< the throttle meter, #e5a50a
};

[[nodiscard]] constexpr Chrome chrome_light() {
    return {.bg = hex(0xf6f5f4), .fg = hex(0x2e3436), .base = hex(0xffffff), .text = hex(0x000000),
            .selected_bg = hex(0x3584e4), .selected_fg = hex(0xffffff), .borders = hex(0xcdc7c2),
            .dim = hex(0x929595), .destructive = hex(0xc01c28), .throttle = hex(0xe5a50a)};
}
[[nodiscard]] constexpr Chrome chrome_dark() {
    return {.bg = hex(0x353535), .fg = hex(0xeeeeec), .base = hex(0x2d2d2d), .text = hex(0xffffff),
            .selected_bg = hex(0x15539e), .selected_fg = hex(0xffffff), .borders = hex(0x1b1b1b),
            .dim = hex(0x919190), .destructive = hex(0xc01c28), .throttle = hex(0xe5a50a)};
}

/// The prefs that change how things look, with their defaults
struct Prefs {
    int  tab_layout   = 2;     ///< gui_tab_layout: 0 tabs, 2 tree
    int  tab_pos      = 1;     ///< gui_tab_pos: 1 left-upper 2 left-lower 3 right-upper 4 right-lower 5 top 6 bottom 7 hidden
    int  ulist_pos    = 3;     ///< gui_ulist_pos: 1..4 as above
    bool ulist_hide   = false; ///< gui_ulist_hide
    bool ulist_buttons = false;///< gui_ulist_buttons
    bool ulist_count  = true;  ///< gui_ulist_count
    bool ulist_icons  = true;  ///< gui_ulist_icons
    bool ulist_color  = true;  ///< gui_ulist_color
    bool ulist_style  = true;  ///< gui_ulist_style: tree + list in the text font/colours
    bool ulist_hosts  = false; ///< gui_ulist_show_hosts
    bool input_style  = true;  ///< gui_input_style
    bool input_nick   = true;  ///< gui_input_nick
    bool input_icon   = true;  ///< gui_input_icon
    bool topicbar     = true;  ///< gui_topicbar
    bool mode_buttons = false; ///< gui_mode_buttons
    int  lagometer    = 1;     ///< 0 off, 1 graph, 2 text, 3 both
    int  throttlemeter = 1;
    bool tab_icons    = true;  ///< gui_tab_icons
    bool tab_dots     = false; ///< gui_tab_dots
    int  tab_small    = 0;     ///< gui_tab_small
    int  tab_trunc    = 20;    ///< gui_tab_trunc
    bool tab_unread   = true;  ///< gui_tab_unread
    bool compact      = false; ///< gui_compact
    bool stamp        = true;  ///< stamp_text
    std::string stamp_format = "%H:%M ";
    bool indent       = true;  ///< text_indent
    bool show_sep     = true;  ///< text_show_sep
    bool thin_sep     = true;  ///< text_thin_sep
    bool show_marker  = true;  ///< text_show_marker
    bool color_nicks  = true;  ///< text_color_nicks
    bool jump_button  = true;  ///< gui_jump_button
    float pane_left   = 128;   ///< gui_pane_left_size
    float pane_right  = 100;   ///< gui_pane_right_size
};

struct Look {
    Chrome  ui;
    Palette pal;
    Prefs   prefs{};
    bool    dark = false;

    float ui_size   = 13.0f;   ///< the GTK interface font
    float text_size = 13.0f;   ///< gui_text_font: "Menlo 13" / "Monospace 9"
    /// gtk-overlay-scrolling: GTK4's thin indicators that float over the
    /// content, or classic scrollbars that take their own 14px (what the
    /// macOS build shows)
    bool    overlay_scrollbars = false;

    [[nodiscard]] static Look light() { return Look{chrome_light(), Palette::light(), {}, false}; }
    [[nodiscard]] static Look dark_mode() { return Look{chrome_dark(), Palette::dark(), {}, true}; }

    // ── derived colours ────────────────────────
    /// the channel tree / user list colours (gui_ulist_style)
    [[nodiscard]] Rgb list_fg() const { return prefs.ulist_style ? pal.fg() : ui.text; }
    [[nodiscard]] Rgb list_bg() const { return prefs.ulist_style ? pal.bg() : ui.base; }
    [[nodiscard]] Rgb list_sel_fg() const { return prefs.ulist_style ? pal.mark_fg() : ui.selected_fg; }
    [[nodiscard]] Rgb list_sel_bg() const { return prefs.ulist_style ? pal.mark_bg() : ui.selected_bg; }
    [[nodiscard]] float list_font() const { return prefs.ulist_style ? text_size : ui_size; }
    [[nodiscard]] Rgb input_fg() const { return prefs.input_style ? pal.fg() : ui.text; }
    [[nodiscard]] Rgb input_bg() const { return prefs.input_style ? pal.bg() : ui.base; }
    /// a hairline "alpha(currentColor, a)"
    [[nodiscard]] Rgb line(float a) const { return ui.fg.fade(a); }

    /// The mayag theme the kit runs under, so var:: tokens and any stock
    /// mayag widget dropped in agree with the GTK chrome.
    [[nodiscard]] Theme theme() const {
        Theme t = dark ? themes::midnight : themes::daylight;
        t.mode = dark ? Mode::dark : Mode::light;
        t.background = ui.bg;
        t.surface = ui.base;
        t.surface_raised = ui.base;
        t.overlay = ui.base;
        t.text_primary = ui.fg;
        t.text_secondary = mix(ui.fg, ui.bg, 0.35f);
        t.text_disabled = ui.dim;
        t.border = ui.borders;
        t.border_strong = mix(ui.borders, ui.fg, 0.25f);
        t.focus_ring = ui.selected_bg;
        t.accent = ui.selected_bg;
        t.accent_hover = lighten(ui.selected_bg, 0.06f);
        t.accent_active = darken(ui.selected_bg, 0.06f);
        t.on_accent = ui.selected_fg;
        t.danger = ui.destructive;
        t.on_danger = hex(0xffffff);
        t.radius_small = 3; t.radius_medium = 4; t.radius_large = 6;
        t.font_size = ui_size;
        t.content_size = text_size;
        t.depth_scale = 0.6f;
        return t;
    }
};

}  // namespace ircpp::ui
