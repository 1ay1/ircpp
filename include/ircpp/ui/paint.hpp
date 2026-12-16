#pragma once
// ircpp/ui/paint.hpp — the engines: how each part of a control is painted
//
// Widgets lay themselves out and name their nodes; the paint of a part
// (the bevel of a button, the frame of an entry, a check indicator, a
// selected row, a menu item ...) comes from here, chosen by the Look's
// engine (skin.hpp). A new engine is a new arm in these functions; a new
// colour scheme needs nothing here at all.
//
// Clearlooks numbers follow the GTK2 engine: greys are shade(bg, k) with
//   k = 1.15 0.95 0.896 0.82 0.7 0.665 0.475 0.45 0.4   (its shade[0..8])
// button and entry borders shade[6], frames shade[5], gradients 1.055 at
// the top to 0.93 at the bottom, prelight bg×1.04, pressed bg×0.88.

#include "base.hpp"

namespace ircpp::ui::paint {

enum class State { normal, hover, pressed, insensitive };

[[nodiscard]] inline State state_of(bool sensitive, bool hov, bool down) {
    return !sensitive ? State::insensitive : down ? State::pressed : hov ? State::hover : State::normal;
}

/// The dark outline of buttons, entries and indicators.
[[nodiscard]] inline Rgb edge(const Look& L, bool sensitive = true) {
    if (L.gtk2()) return sensitive ? shade(L.shade(0.475f), 1.04f) : L.shade(0.7f);
    return sensitive ? L.ui.borders : L.ui.borders.fade(0.6f);
}

/// A button's face around `n` (already padded and sized).
[[nodiscard]] inline Node button(const Look& L, Node n, State st, bool is_default = false, bool destructive = false) {
    const Chrome& k = L.ui;
    const float r = L.skin->radius;
    const bool down = st == State::pressed, hov = st == State::hover, off = st == State::insensitive;
    if (destructive) {
        const Rgb f = down ? hex(0xa51d2d) : hov ? hex(0xd42a35) : k.destructive;
        return Node(node(std::move(n)) | radius(r) | bg(off ? f.fade(0.6f) : f) | border(1, hex(0xa51d2d)));
    }
    if (L.gtk2()) {
        const Rgb fill = down ? L.shade(0.88f) : hov ? L.shade(1.04f) : k.bg;
        const Rgb top = shade(fill, down ? 0.97f : 1.055f), bot = shade(fill, down ? 1.0f : 0.93f);
        Rgb e = edge(L, !off);
        if (is_default && !off) e = shade(e, 0.75f);
        auto b = node(std::move(n)) | radius(r) | linear_gradient(top, bot) | border(1, e)
               | shadow(0, colors::white.fade(L.dark ? 0.05f : 0.55f), {0, 1});    // the relief under it
        if (down) return Node(std::move(b) | inner_shadow(0, colors::black.fade(0.12f), {0, 1}));
        if (off) return Node(std::move(b) | opacity(0.75f));
        return Node(std::move(b) | inner_shadow(0, colors::white.fade(L.dark ? 0.08f : 0.6f), {0, 1}));
    }
    Rgb top = mix(k.bg, colors::white, 0.07f), bot = mix(k.bg, colors::black, 0.05f);
    if (down)     { top = mix(k.bg, colors::black, 0.12f); bot = mix(k.bg, colors::black, 0.04f); }
    else if (hov) { top = mix(k.bg, colors::white, 0.12f); bot = mix(k.bg, colors::black, 0.02f); }
    Rgb e = k.borders;
    if (off) { top = top.fade(0.6f); bot = bot.fade(0.6f); e = e.fade(0.6f); }
    if (is_default) e = k.selected_bg;
    auto b = node(std::move(n)) | radius(r) | linear_gradient(top, bot) | border(1, e);
    if (is_default) return Node(std::move(b) | inner_shadow(1.5f, k.selected_bg.fade(0.35f), {0, 0}));
    if (down) return Node(std::move(b) | inner_shadow(1.0f, colors::black.fade(0.45f), {1, 1}));
    return Node(std::move(b));
}

/// The frame of a text field around `n`, filled with `fill`.
[[nodiscard]] inline Node field(const Look& L, Node n, Rgb fill, bool focus, bool sensitive, bool square = false) {
    const Chrome& k = L.ui;
    const float r = square ? 0.0f : L.gtk2() ? L.skin->radius : 2.0f;
    if (L.gtk2()) {
        const Rgb e = focus ? shade(k.selected_bg, 0.65f) : edge(L, sensitive);
        // an insensitive entry shows the window colour through it
        auto b = node(std::move(n)) | radius(r) | bg(sensitive || square ? fill : k.bg) | border(1, e);
        if (focus) return Node(std::move(b) | inner_shadow(0, shade(k.selected_bg, 1.3f), {0, 0}) | inner_shadow(2.0f, k.selected_bg.fade(0.5f), {0, 0}));
        return Node(std::move(b) | inner_shadow(0, L.shade(0.82f).fade(0.7f), {1, 1}));
    }
    auto b = node(std::move(n)) | radius(r) | bg(fill) | border(1, focus && !square ? k.selected_bg : k.borders);
    if (square) return Node(std::move(b));
    return Node(std::move(b) | inner_shadow(0.0f, colors::black.fade(0.14f), {0, 1}));
}

/// A filled arrow: the GTK2 triangles, or the small pan-* glyphs.
[[nodiscard]] inline Node arrow(const Look& L, char dir, Rgb c, float box_px = 14) {
    const bool solid = L.gtk2();
    const char* g = solid ? (dir == 'l' ? "\u25C0" : dir == 'r' ? "\u25B6" : dir == 'u' ? "\u25B2" : "\u25BC")
                          : (dir == 'l' ? "\u25C2" : dir == 'r' ? "\u25B8" : dir == 'u' ? "\u25B4" : "\u25BE");
    return (h(text_owned(std::string{g}) | glyph_size(box_px * (solid ? 0.5f : 0.75f)) | fg(c))
            | center | size(box_px, box_px)).build();
}

/// A check or radio indicator. `in_menu`: menus draw only the mark.
[[nodiscard]] inline Node indicator(const Look& L, bool on, bool hov, bool sensitive, bool radio, bool in_menu = false,
                                    Rgb menu_ink = {}) {
    const Chrome& k = L.ui;
    const float s = L.skin->check_size;
    if (L.gtk2()) {
        const Rgb ink = in_menu ? menu_ink : sensitive ? k.text : k.dim;
        Node mark = !on ? gap_box(0, 0)
                  : radio ? (box() | size(5, 5) | pill | bg(ink)).build()
                          : Node(text<"\u2714"> | glyph_size(10) | fg(ink));
        if (in_menu) return (h(node(std::move(mark))) | center | size(s, s)).build();
        auto b = h(node(std::move(mark))) | center | size(s, s) | bg(hov && sensitive ? shade(k.base, 0.97f) : k.base)
               | border(1, edge(L, sensitive)) | radius(radio ? s / 2 : 1.0f)
               | inner_shadow(0, L.shade(0.82f).fade(0.6f), {1, 1});
        return Node(std::move(b));
    }
    const Rgb e = on ? k.selected_bg : hov ? k.selected_bg : k.text.fade(0.55f);
    Node mark = on ? (radio ? (box() | size(5, 5) | pill | bg(k.selected_fg)).build()
                            : Node(text<"\u2713"> | glyph_size(11) | bold | fg(k.selected_fg)))
                   : gap_box(0, 0);
    if (in_menu)
        return (h(node(std::move(mark))) | center | size(14, 14) | bg(on ? k.selected_bg : k.base)
                | border(1, on ? k.selected_bg : menu_ink.fade(0.45f)) | radius(radio ? 7.0f : 3.0f)).build();
    auto b = h(node(std::move(mark))) | center | size(s, s) | bg(on ? k.selected_bg : k.base)
           | border(1, e) | radius(radio ? s / 2 : 2.0f);
    return sensitive ? Node(std::move(b)) : Node(std::move(b) | opacity(0.5f));
}

/// A separator: GTK2's etched pair (dark over light), or one hairline.
[[nodiscard]] inline Node separator(const Look& L, bool vertical = false) {
    if (!L.gtk2()) return vertical ? vline(L.ui.borders) : hline(L.ui.borders);
    const Rgb dark = L.shade(0.82f), light = L.dark ? L.shade(1.25f) : colors::white;
    if (vertical) return (h(box() | width(1) | bg(dark), box() | width(1) | bg(light))).build();
    return (v(box() | height(1) | bg(dark), box() | height(1) | bg(light))).build();
}

/// The selected row of a list or tree (`focused`: the list has the focus).
[[nodiscard]] inline Node selected_row(const Look& L, Node n, Rgb sel) {
    if (!L.gtk2()) return Node(node(std::move(n)) | bg(sel));
    return Node(node(std::move(n)) | linear_gradient(shade(sel, 1.06f), shade(sel, 0.94f))
                | inner_shadow(0, shade(sel, 0.85f), {0, -1}));
}

/// A column header button.
[[nodiscard]] inline Node header(const Look& L, Node n, bool hov) {
    const Chrome& k = L.ui;
    if (!L.gtk2()) return Node(node(std::move(n)) | bg(hov ? k.fg.fade(0.05f) : k.base.fade(0.0f)));
    const Rgb fill = hov ? L.shade(1.04f) : k.bg;
    return Node(node(std::move(n)) | linear_gradient(shade(fill, 1.055f), shade(fill, 0.93f))
                | inner_shadow(0, colors::white.fade(L.dark ? 0.06f : 0.7f), {1, 1}));
}
/// The rule between header buttons and under the header row.
[[nodiscard]] inline Rgb header_rule(const Look& L) { return L.gtk2() ? L.shade(0.7f) : L.ui.fg.fade(0.18f); }

/// The highlight of a menu item under the pointer (also the open menu bar title).
[[nodiscard]] inline Node menu_item(const Look& L, Node n, bool hot) {
    const Chrome& k = L.ui;
    if (!hot) return n;
    if (!L.gtk2()) return Node(node(std::move(n)) | bg(k.selected_bg));
    return Node(node(std::move(n)) | radius(1) | linear_gradient(shade(k.selected_bg, 1.06f), shade(k.selected_bg, 0.9f))
                | border(1, shade(k.selected_bg, 0.8f)));
}

/// A drop-down menu's body.
[[nodiscard]] inline Node menu_box(const Look& L, Node n) {
    if (!L.gtk2()) return Node(node(std::move(n)) | bg(L.ui.base) | border(1, colors::black.fade(0.23f)));
    const Rgb fill = L.dark ? L.shade(1.1f) : shade(L.ui.bg, 1.08f);
    return Node(node(std::move(n)) | bg(fill) | border(1, L.shade(0.6f)) | shadow(4, colors::black.fade(0.18f), {0, 2}));
}
/// The colour behind a menu's rows (for separators and gutters).
[[nodiscard]] inline Rgb menu_bg(const Look& L) {
    return !L.gtk2() ? L.ui.base : L.dark ? L.shade(1.1f) : shade(L.ui.bg, 1.08f);
}

/// The menu bar strip.
[[nodiscard]] inline Node menubar(const Look& L, Node n) {
    if (!L.gtk2()) return Node(node(std::move(n)) | bg(L.ui.bg));
    return Node(node(std::move(n)) | linear_gradient(L.ui.bg, L.shade(0.95f))
                | inner_shadow(0, L.shade(0.82f), {0, -1}));
}

/// A tooltip around `n`.
[[nodiscard]] inline Node tooltip(const Look& L, Node n) {
    const Chrome& k = L.ui;
    if (L.gtk2()) return Node(node(std::move(n)) | pad(4, 4) | bg(k.tooltip_bg) | border(1, k.tooltip_fg));
    return Node(node(std::move(n)) | pad(6, 10) | radius(6) | bg(k.tooltip_bg.fade(0.97f)) | border(1, k.borders));
}

}  // namespace ircpp::ui::paint
