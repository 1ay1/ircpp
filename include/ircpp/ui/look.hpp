#pragma once
// ircpp/look.hpp — the window chrome around the chat
//
// Two halves:
//
//   * the WINDOW colours and the way controls are drawn: the skin
//     (skin.hpp: an engine plus a colour scheme; Clearlooks, GTK2's GNOME 2
//     look, by default);
//   * the TEXT colours: the palette (palette.hpp), used by the chat box
//     and, with gui_ulist_style / gui_input_style on (the default), by the
//     channel tree, the user list and the input box.
//
// Plus the handful of prefs that change looks (named after the classic
// gui_* / text_* settings, so a config can map onto them).

#include "skin.hpp"

#include <mayag/mayag.hpp>

#include <string>

namespace ircpp::ui {

using namespace mayag;
using namespace mayag::dsl;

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
    float text_size   = 13;    ///< the chat font's size (logical px)
    std::string chat_font;     ///< the chat font family ("": the platform's monospace)
    int   chat_style  = 1;     ///< 0: classic columns, 1: modern (grouped messages, avatars)
    int   caret_shape = 0;     ///< the input box's caret: 0 block, 1 bar, 2 underline
    bool  caret_blink = true;
    bool  input_flush = true;  ///< the modern input: a flush bar (else a framed box with room around it)
    int   group_gap   = 5;     ///< modern chat: minutes of quiet that start a new group
};

struct Look {
    Chrome  ui;
    Palette pal;
    Prefs   prefs{};
    bool    dark = false;
    const Skin* skin = &skins().front();   ///< the engine and metrics the chrome is drawn with

    /// The platform's dialog font, in logical px (the DPI scale is applied
    /// on top): 13 on macOS (the system font) and GTK, 12 on Windows
    /// (Segoe UI 9pt at 96 dpi).
#if defined(_WIN32)
    float ui_size   = 12.0f;
#else
    float ui_size   = 13.0f;
#endif
    float text_size = 13.0f;   ///< gui_text_font: "Menlo 13" / "Monospace 9"
    /// gtk-overlay-scrolling: GTK4's thin indicators that float over the
    /// content, or classic scrollbars that take their own 14px (what the
    /// macOS build shows)
    bool    overlay_scrollbars = false;

    /// The look of theme `id` (skins(); unknown names get the default).
    [[nodiscard]] static Look of(std::string_view id, bool dark) {
        const Skin& s = find_skin(id);
        const Chrome& k = dark ? s.dark : s.light;
        const auto& own = dark ? s.pal_dark : s.pal_light;
        // a theme that is dark in both modes (Synthwave, Phosphor) draws as dark
        const bool looks_dark = luma(k.base) < 0.45f;
        return Look{k, own ? *own : looks_dark ? Palette::dark() : Palette::light(), {}, looks_dark, &s};
    }
    [[nodiscard]] static Look light() { return of({}, false); }
    [[nodiscard]] static Look dark_mode() { return of({}, true); }

    // ── the engine ─────────────────────────────
    [[nodiscard]] Engine engine() const { return skin->engine; }
    [[nodiscard]] bool gtk2() const { return skin->engine == Engine::clearlooks; }
    [[nodiscard]] bool modern() const { return skin->engine == Engine::modern; }
    /// Tighter spacing (the default theme): `roomy` normally, `tight` when compact.
    [[nodiscard]] bool compact() const { return skin->compact; }
    [[nodiscard]] float dense(float roomy, float tight) const { return skin->compact ? tight : roomy; }
    /// A corner of `v` px as this theme draws it: a square-cornered theme
    /// (radius 2 or less) caps every corner at its own radius, pills too.
    [[nodiscard]] float r(float v) const { return skin->radius <= 2.0f ? std::min(v, skin->radius) : v; }
    /// shade(bg, k): the engines' derived greys
    [[nodiscard]] Rgb shade(float k) const { return ircpp::ui::shade(ui.bg, k); }
    /// a classic scrollbar's width (0 with overlay scrollbars)
    [[nodiscard]] float scrollbar_w() const { return overlay_scrollbars ? 0.0f : skin->scrollbar_w; }

    // ── derived colours ────────────────────────
    /// the channel tree / user list colours (gui_ulist_style)
    [[nodiscard]] Rgb list_fg() const { return prefs.ulist_style ? pal.fg() : ui.text; }
    [[nodiscard]] Rgb list_bg() const {
        const Rgb b = prefs.ulist_style ? pal.bg() : ui.base;
        // modern: the side panes sit a shade off the chat, which gives the window its structure
        return skin->engine == Engine::modern ? mix(b, pal.fg(), dark ? 0.035f : 0.03f) : b;
    }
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
        t.radius_small = skin->radius; t.radius_medium = skin->radius + 1; t.radius_large = skin->radius + 3;
        t.font_size = ui_size;
        t.content_size = text_size;
        t.depth_scale = 0.6f;
        return t;
    }
};

}  // namespace ircpp::ui
