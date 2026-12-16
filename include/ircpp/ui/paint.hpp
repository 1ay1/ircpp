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
#include "icons.hpp"

namespace ircpp::ui::paint {

enum class State { normal, hover, pressed, insensitive };

[[nodiscard]] inline State state_of(bool sensitive, bool hov, bool down) {
    return !sensitive ? State::insensitive : down ? State::pressed : hov ? State::hover : State::normal;
}

// ── the modern engine's materials ──────────────────────────────────────

/// A hairline in the text colour: modern borders and rules.
[[nodiscard]] inline Rgb hair(const Look& L, float a = 0.12f) { return L.ui.fg.fade(L.dark ? a * 0.9f : a); }
/// A raised surface: buttons, menus, cards on the window colour.
[[nodiscard]] inline Rgb raised(const Look& L) {
    return L.dark ? mix(L.ui.bg, colors::white, 0.055f) : mix(L.ui.bg, colors::white, 0.8f);
}
/// The soft drop shadow under raised things.
[[nodiscard]] inline Rgb drop(const Look& L, float a = 0.07f) { return colors::black.fade(L.dark ? a * 3.5f : a); }

/// A glow of `c` around `n` in a glowing theme (nothing in the others);
/// `k` scales it (a hover glows less than a selection).
[[nodiscard]] inline Node neon(const Look& L, Node n, Rgb c, float k = 1.0f) {
    const float g = L.glow() * k;
    if (g <= 0.0f) return n;
    return Node(node(std::move(n)) | shadow(3.0f + 9.0f * g, c.fade(0.6f * g), {0, 0}));
}
/// A popup's face (menus, tooltips): never as see-through as the glass
/// panes, or the text under it would read through.
[[nodiscard]] inline Rgb popup_face(const Look& L) {
    Rgb c = raised(L);
    c.a = std::max(c.a, 0.96f);
    return c;
}
/// A popup's edge: a hairline, or a lit one in a glowing theme.
[[nodiscard]] inline Rgb popup_edge(const Look& L, float a = 0.13f) {
    return L.glow() > 0.0f ? L.ui.selected_bg.fade(0.25f + 0.3f * L.glow()) : hair(L, a);
}

/// The dark outline of buttons, entries and indicators.
[[nodiscard]] inline Rgb edge(const Look& L, bool sensitive = true) {
    if (L.gtk2()) return sensitive ? shade(L.shade(0.475f), 1.04f) : L.shade(0.7f);
    if (L.modern()) return sensitive ? hair(L, 0.16f) : hair(L, 0.08f);
    return sensitive ? L.ui.borders : L.ui.borders.fade(0.6f);
}

/// A button's face around `n` (already padded and sized).
[[nodiscard]] inline Node button(const Look& L, Node n, State st, bool is_default = false, bool destructive = false) {
    const Chrome& k = L.ui;
    const float r = L.skin->radius;
    const bool down = st == State::pressed, hov = st == State::hover, off = st == State::insensitive;
    if (destructive) {
        const Rgb f = down ? darken(k.destructive, 0.08f) : hov ? lighten(k.destructive, 0.06f) : k.destructive;
        if (L.modern()) return Node(node(std::move(n)) | radius(L.r(r)) | bg(off ? f.fade(0.5f) : f) | shadow(2, drop(L, 0.1f), {0, 1}));
        return Node(node(std::move(n)) | radius(r) | bg(off ? f.fade(0.6f) : f) | border(1, darken(k.destructive, 0.08f)));
    }
    if (L.modern()) {
        if (is_default) {
            const Rgb a = k.selected_bg;
            const Rgb f = down ? darken(a, 0.07f) : hov ? lighten(a, 0.05f) : a;
            auto b = node(std::move(n)) | radius(L.r(r)) | bg(off ? f.fade(0.45f) : f) | border(1, darken(a, 0.05f));
            if (off || down) return Node(std::move(b));
            if (L.glow() > 0.0f) return neon(L, Node(std::move(b)), a, hov ? 1.0f : 0.75f);
            return Node(std::move(b) | shadow(3, a.fade(0.3f), {0, 1}));
        }
        const Rgb face = raised(L);
        const Rgb f = down ? mix(face, k.fg, 0.1f) : hov ? mix(face, k.fg, 0.045f) : face;
        auto b = node(std::move(n)) | radius(L.r(r)) | bg(f)
               | border(1, hov && L.glow() > 0.0f ? k.selected_bg.fade(0.6f) : hair(L, hov ? 0.2f : 0.15f));
        if (off) return Node(std::move(b) | opacity(0.55f));
        if (down) return Node(std::move(b));
        if (hov && L.glow() > 0.0f) return neon(L, Node(std::move(b)), k.selected_bg, 0.5f);
        return Node(std::move(b) | shadow(2, drop(L), {0, 1}));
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
    if (L.modern()) {
        auto b = node(std::move(n)) | radius(L.r(square ? L.skin->radius + 2 : L.skin->radius)) | bg(sensitive ? fill : mix(fill, k.bg, 0.6f))
               | border(1, focus ? k.selected_bg : hair(L, square ? 0.08f : 0.16f));
        if (focus && L.glow() > 0.0f) return neon(L, Node(std::move(b)), k.selected_bg);
        if (focus) return Node(std::move(b) | shadow(4, k.selected_bg.fade(0.35f), {0, 0}));
        return Node(std::move(b));
    }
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
    if (L.modern()) return chevron(dir, c, box_px);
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
    if (L.modern()) {
        if (in_menu) {
            Node mark = !on ? gap_box(0, 0)
                      : radio ? (box() | size(6, 6) | radius(L.r(999)) | bg(menu_ink)).build()
                              : Node(text<"\u2713"> | glyph_size(12) | bold | fg(menu_ink));
            return (h(node(std::move(mark))) | center | size(14, 14)).build();
        }
        Node mark = !on ? gap_box(0, 0)
                  : radio ? (box() | size(6, 6) | radius(L.r(999)) | bg(k.selected_fg)).build()
                          : Node(text<"\u2713"> | glyph_size(11) | bold | fg(k.selected_fg));
        auto b = h(node(std::move(mark))) | center | size(s, s) | radius(L.r(radio ? s / 2 : 4.0f))
               | bg(on ? k.selected_bg : k.base) | border(1, on ? k.selected_bg : hov ? k.selected_bg.fade(0.8f) : hair(L, 0.3f));
        if (!sensitive) return Node(std::move(b) | opacity(0.45f));
        return on ? neon(L, Node(std::move(b)), k.selected_bg, 0.8f) : Node(std::move(b));
    }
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
    if (L.modern()) return vertical ? vline(hair(L, 0.1f)) : hline(hair(L, 0.1f));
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
    if (L.modern()) return Node(node(std::move(n)) | bg(hov ? k.fg.fade(0.04f) : k.base.fade(0.0f)));
    if (!L.gtk2()) return Node(node(std::move(n)) | bg(hov ? k.fg.fade(0.05f) : k.base.fade(0.0f)));
    const Rgb fill = hov ? L.shade(1.04f) : k.bg;
    return Node(node(std::move(n)) | linear_gradient(shade(fill, 1.055f), shade(fill, 0.93f))
                | inner_shadow(0, colors::white.fade(L.dark ? 0.06f : 0.7f), {1, 1}));
}
/// The rule between header buttons and under the header row.
[[nodiscard]] inline Rgb header_rule(const Look& L) {
    return L.gtk2() ? L.shade(0.7f) : L.modern() ? hair(L, 0.08f) : L.ui.fg.fade(0.18f);
}

/// The highlight of a menu item under the pointer (also the open menu bar title).
[[nodiscard]] inline Node menu_item(const Look& L, Node n, bool hot) {
    const Chrome& k = L.ui;
    if (!hot) return n;
    if (L.modern()) return neon(L, Node(node(std::move(n)) | radius(L.r(5)) | bg(k.selected_bg)), k.selected_bg, 0.6f);
    if (!L.gtk2()) return Node(node(std::move(n)) | bg(k.selected_bg));
    return Node(node(std::move(n)) | radius(1) | linear_gradient(shade(k.selected_bg, 1.06f), shade(k.selected_bg, 0.9f))
                | border(1, shade(k.selected_bg, 0.8f)));
}

/// A drop-down menu's body.
[[nodiscard]] inline Node menu_box(const Look& L, Node n) {
    if (L.modern())
        return neon(L, Node(node(std::move(n)) | radius(L.r(8)) | bg(popup_face(L)) | border(1, popup_edge(L))
                            | shadow(16, colors::black.fade(L.dark ? 0.5f : 0.16f), {0, 6})), L.ui.selected_bg, 0.35f);
    if (!L.gtk2()) return Node(node(std::move(n)) | bg(L.ui.base) | border(1, colors::black.fade(0.23f)));
    const Rgb fill = L.dark ? L.shade(1.1f) : shade(L.ui.bg, 1.08f);
    return Node(node(std::move(n)) | bg(fill) | border(1, L.shade(0.6f)) | shadow(4, colors::black.fade(0.18f), {0, 2}));
}
/// The colour behind a menu's rows (for separators and gutters).
[[nodiscard]] inline Rgb menu_bg(const Look& L) {
    if (L.modern()) return popup_face(L);
    return !L.gtk2() ? L.ui.base : L.dark ? L.shade(1.1f) : shade(L.ui.bg, 1.08f);
}

/// The menu bar strip.
[[nodiscard]] inline Node menubar(const Look& L, Node n) {
    if (L.modern()) return Node(node(std::move(n)) | bg(L.ui.bg) | inner_shadow(0, hair(L, 0.08f), {0, -1}));
    if (!L.gtk2()) return Node(node(std::move(n)) | bg(L.ui.bg));
    return Node(node(std::move(n)) | linear_gradient(L.ui.bg, L.shade(0.95f))
                | inner_shadow(0, L.shade(0.82f), {0, -1}));
}

/// A tooltip around `n`.
[[nodiscard]] inline Node tooltip(const Look& L, Node n) {
    const Chrome& k = L.ui;
    if (L.gtk2()) return Node(node(std::move(n)) | pad(4, 4) | bg(k.tooltip_bg) | border(1, k.tooltip_fg));
    if (L.modern())
        return Node(node(std::move(n)) | pad(6, 10) | radius(L.r(7)) | bg(popup_face(L)) | border(1, popup_edge(L, 0.14f))
                    | shadow(10, colors::black.fade(L.dark ? 0.45f : 0.14f), {0, 4}));
    return Node(node(std::move(n)) | pad(6, 10) | radius(6) | bg(k.tooltip_bg.fade(0.97f)) | border(1, k.borders));
}

}  // namespace ircpp::ui::paint
