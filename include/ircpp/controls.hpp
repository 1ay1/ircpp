#pragma once
// ircpp/controls.hpp — classic GTK2-era controls
//
// The shapes, in GTK CSS terms:
//
//   button        1px @borders, radius 3, padding 2px 9px, min-height 19,
//                 a vertical gradient (white .07 -> black .05); hover white
//                 .12 -> black .02; :active black .12 -> .04
//   default       outlined in the accent with a 1px inset accent glow (.35)
//   destructive   #c01c28 on white text, #a51d2d border, hover #d42a35
//   entry         1px @borders (accent when focused), radius 2, min-height
//                 22, inset 0 1px black .14, @theme_base_color, padding 0 5px
//   check/radio   13px, 1px border alpha(text, .55), radius 2 / 50%
//   spinbutton    text (min 3em) and -/+ buttons 14px wide with a left border
//   frame         1px @borders, square
//   notebook tab  the current one: fg + inset 0 -3px accent
//
// Every control draws what it is given and names one node (id_of(id[, i]));
// insensitive controls get no id, so they can't be hovered or clicked.

#include "icons.hpp"
#include "ircfmt.hpp"
#include "ui.hpp"

#include <optional>

namespace ircpp {

inline constexpr std::size_t no_index = static_cast<std::size_t>(-1);
/// parts of a compound control that aren't an option index (as mayag's)
inline constexpr std::size_t part_dec  = 1u << 20;
inline constexpr std::size_t part_inc  = part_dec + 1;
inline constexpr std::size_t part_menu = part_dec + 2;

namespace detail {
[[nodiscard]] inline std::uint64_t nid(std::string_view id, std::size_t i) {
    return i == no_index ? node_id(id) : node_id(id, i);
}
template <class E>
[[nodiscard]] Node named(E&& e, std::string_view id, std::size_t i, bool sensitive = true) {
    Node n = Node(std::forward<E>(e));
    if (sensitive && !id.empty()) n.style().id = nid(id, i);
    return n;
}
}  // namespace detail

// ── button ──────────────────────────────────────────────────────────────

struct ButtonOpts {
    bool  is_default  = false;   ///< suggested-action: what Return presses
    bool  destructive = false;   ///< destructive-action
    bool  flat        = false;   ///< .flat: no frame until hovered
    bool  checked     = false;   ///< a toggle button that's down
    bool  sensitive   = true;
    float min_width   = 0;       ///< dialog buttons: 85
    float pad_x       = 9;       ///< text-button 9px; the nick/tab buttons 4px
    float pad_y       = 2;
    float min_height  = 19;
    std::optional<Node> icon{};  ///< drawn before the label
};

[[nodiscard]] inline Node button_face(const Ui& u, Node content, bool hov, bool down, const ButtonOpts& o) {
    const Chrome& k = u.L.ui;
    Rgb top = mix(k.bg, colors::white, 0.07f), bot = mix(k.bg, colors::black, 0.05f);
    if (down)      { top = mix(k.bg, colors::black, 0.12f); bot = mix(k.bg, colors::black, 0.04f); }
    else if (hov)  { top = mix(k.bg, colors::white, 0.12f); bot = mix(k.bg, colors::black, 0.02f); }
    Rgb edge = k.borders;
    if (o.destructive) {
        const Rgb f = down ? hex(0xa51d2d) : hov ? hex(0xd42a35) : k.destructive;
        top = bot = f;
        edge = hex(0xa51d2d);
    }
    if (!o.sensitive) { top = top.fade(0.6f); bot = bot.fade(0.6f); edge = edge.fade(0.6f); }
    if (o.is_default && !o.destructive) edge = k.selected_bg;

    auto n = node(std::move(content)) | center
           | pad(o.pad_y, o.pad_x) | min_size(o.min_width, o.min_height + 2 * o.pad_y + 2)
           | radius(3);
    if (o.flat && !hov && !down && !o.checked) return Node(std::move(n));
    if (o.is_default && !o.destructive)
        return Node(std::move(n) | linear_gradient(top, bot) | border(1, edge)
                    | inner_shadow(1.5f, k.selected_bg.fade(0.35f), {0, 0}));
    if (o.checked)
        return Node(std::move(n) | linear_gradient(top, bot) | border(1, edge)
                    | inner_shadow(1.0f, colors::black.fade(0.45f), {1, 1}));
    return Node(std::move(n) | linear_gradient(top, bot) | border(1, edge));
}

[[nodiscard]] inline Node button(const Ui& u, std::string_view id, std::string_view text_,
                                 ButtonOpts o = {}, std::size_t i = no_index) {
    const auto id64 = detail::nid(id, i);
    const bool hov = o.sensitive && u.hovered(id64), down = o.sensitive && u.pressed(id64);
    const Rgb ink = !o.sensitive ? u.L.ui.dim : o.destructive ? colors::white : u.L.ui.fg;
    std::vector<Node> kids;
    if (o.icon) kids.push_back(std::move(*o.icon));
    if (!text_.empty()) kids.push_back(Node(label_c(u, text_, ink)));
    Node face = button_face(u, (h_list(std::move(kids), 4) | align(Align::center)).build(), hov, down || o.checked, o);
    if (o.sensitive) {
        face.style().id = id64;
        face.style().cursor = CursorShape::pointer;
    }
    return face;
}

/// The row of buttons at the bottom of a dialog (its action area):
/// right-aligned, 6px apart, every button at least 85px wide.
[[nodiscard]] inline Node dialog_buttons(std::vector<Node> buttons, float margin = 6) {
    return (h(spacer(), h_list(std::move(buttons), 6)) | pad(margin) | fill_width()).build();
}

// ── entry ───────────────────────────────────────────────────────────────

struct EntryOpts {
    std::string placeholder;
    bool  focused   = false;   ///< draw the focus border and the caret
    bool  sensitive = true;
    bool  error     = false;   ///< the dialog-error secondary icon
    bool  password  = false;
    bool  input_style = false; ///< the input box with gui_input_style: chat font + colours, square
    float width     = 0;       ///< 0: grow
    int   caret     = -1;      ///< caret after this many bytes; -1: the end
};

[[nodiscard]] inline Node entry(const Ui& u, std::string_view id, std::string_view value,
                                EntryOpts o = {}, std::size_t i = no_index) {
    const Look& L = u.L;
    const auto id64 = detail::nid(id, i);
    const bool focus = o.focused || (o.sensitive && u.focused(id64));
    const bool is_input = o.input_style && L.prefs.input_style;
    const Rgb bgc = is_input ? L.pal.bg() : L.ui.base;
    const Rgb ink = !o.sensitive ? L.ui.dim : is_input ? L.pal.fg() : L.ui.text;
    const float fs = is_input ? L.text_size : L.ui_size;

    std::string shown = o.password ? std::string(static_cast<std::size_t>(utf8_len(value)), '*')
                                   : std::string{value};
    std::vector<Node> kids;
    if (shown.empty() && !o.placeholder.empty() && !focus) {
        kids.push_back((text_owned(o.placeholder) | font(fs) | fg(L.ui.dim)).build());
    } else {
        const std::size_t at = o.caret < 0 ? shown.size() : std::min(shown.size(), static_cast<std::size_t>(o.caret));
        auto run = [&](std::string s) {
            auto t = text_owned(std::move(s)) | font(fs) | fg(ink) | rigid;
            return is_input ? Node(std::move(t) | monospace) : Node(std::move(t));
        };
        if (at > 0) kids.push_back(run(shown.substr(0, at)));
        if (focus) kids.push_back((box() | size(1, fs + 2) | bg(ink)).build());   // the caret
        if (at < shown.size()) kids.push_back(run(shown.substr(at)));
    }
    std::vector<Node> row;
    row.push_back((h_list(std::move(kids)) | align(Align::center) | grow() | clip).build());
    if (o.error) row.push_back(error_icon(14));
    auto n = h_list(std::move(row), 4) | align(Align::center) | pad(0, 5) | min_size(0, 24)
           | bg(bgc) | border(1, focus && !is_input ? L.ui.selected_bg : L.ui.borders)
           | radius(is_input ? 0.0f : 2.0f)
           | cursor(CursorShape::text);
    Node e = is_input ? Node(std::move(n)) : Node(std::move(n) | inner_shadow(0.0f, colors::black.fade(0.14f), {0, 1}));
    if (o.width > 0) e.style().layout.width = px(o.width);
    else { e.style().layout.grow = 1.0f; e.style().layout.shrink = 1.0f; }
    if (o.sensitive) e.style().id = id64;
    return e;
}

// ── check and radio ─────────────────────────────────────────────────────

[[nodiscard]] inline Node check_box(const Ui& u, bool on, bool hov, bool sensitive, bool radio) {
    const Chrome& k = u.L.ui;
    const Rgb edge = on ? k.selected_bg : hov ? k.selected_bg : k.text.fade(0.55f);
    Node mark = on ? (radio ? (box() | size(5, 5) | pill | bg(k.selected_fg)).build()
                            : Node(text<"\u2713"> | glyph_size(11) | bold | fg(k.selected_fg)))
                   : gap_box(0, 0);
    auto b = node(std::move(mark)) | center | size(13, 13) | bg(on ? k.selected_bg : k.base)
           | border(1, edge) | radius(radio ? 6.5f : 2.0f);
    return sensitive ? Node(std::move(b)) : Node(std::move(b) | opacity(0.5f));
}

[[nodiscard]] inline Node check(const Ui& u, std::string_view id, bool on, std::string_view caption,
                                bool sensitive = true, std::size_t i = no_index, bool radio = false) {
    const auto id64 = detail::nid(id, i);
    const bool hov = sensitive && u.hovered(id64);
    std::vector<Node> kids;
    kids.push_back((node(check_box(u, on, hov, sensitive, radio)) | margin(0, 0, 0, 3)).build());
    if (!caption.empty()) kids.push_back(Node(label_c(u, caption, sensitive ? u.L.ui.fg : u.L.ui.dim)));
    Node n = (h_list(std::move(kids), 6) | align(Align::center) | pad(2, 2)).build();
    if (sensitive) { n.style().id = id64; n.style().cursor = CursorShape::pointer; }
    return n;
}
[[nodiscard]] inline Node radio(const Ui& u, std::string_view id, bool on, std::string_view caption,
                                bool sensitive = true, std::size_t i = no_index) {
    return check(u, id, on, caption, sensitive, i, true);
}

// ── spin button, combo box ──────────────────────────────────────────────

[[nodiscard]] inline Node spin(const Ui& u, std::string_view id, std::string_view value,
                               bool sensitive = true, std::size_t i = no_index) {
    const Chrome& k = u.L.ui;
    const auto id64 = detail::nid(id, i);
    const Rgb ink = sensitive ? k.text : k.dim;
    const auto part = [&](const char* g, std::size_t which) {
        const bool hov = sensitive && u.hovered(node_id(id, which));
        Node b = (h(text_owned(g) | glyph_size(10) | fg(ink)) | center | size(14, 22)
                  | bg(hov ? k.fg.fade(0.08f) : k.base)).build();
        if (sensitive) b.style().id = node_id(id, which);
        return b;
    };
    Node n = (h(h(text_owned(std::string{value}) | font(u.L.ui_size) | fg(ink)) | align(Align::center)
                    | pad(0, 5) | min_size(u.L.ui_size * 3, 0) | grow(),
                box() | size(1, 22) | bg(k.borders), part("\u2212", part_dec),
                box() | size(1, 22) | bg(k.borders), part("+", part_inc))
              | min_size(0, 24) | bg(k.base) | border(1, u.focused(id64) ? k.selected_bg : k.borders)
              | radius(2) | clip).build();
    if (sensitive) n.style().id = id64;
    return n;
}

/// A GtkDropDown: the button look with the value and a pan-down arrow.
[[nodiscard]] inline Node combo(const Ui& u, std::string_view id, std::string_view value,
                                bool sensitive = true, float width_px = 0, std::size_t i = no_index) {
    const auto id64 = detail::nid(id, i);
    const bool hov = sensitive && u.hovered(id64);
    const Rgb ink = sensitive ? u.L.ui.fg : u.L.ui.dim;
    Node content = (h(label_c(u, value, ink) | grow(), node(arrow_icon('d', ink, 14)))
                    | gap(6) | align(Align::center) | fill_width()).build();
    ButtonOpts o{.sensitive = sensitive, .pad_x = 6};
    Node b = button_face(u, std::move(content), hov, sensitive && u.pressed(id64), o);
    if (width_px > 0) b.style().layout.width = px(width_px);
    if (sensitive) { b.style().id = id64; b.style().cursor = CursorShape::pointer; }
    return b;
}

// ── frame, separator, section ───────────────────────────────────────────

/// GtkFrame (shadow in / etched): a square 1px @borders box.
[[nodiscard]] inline Node frame(const Ui& u, Node content) {
    return (node(std::move(content)) | border(1, u.L.ui.borders) | radius(0) | clip).build();
}

/// A frame whose label sits in its top edge.
[[nodiscard]] inline Node labeled_frame(const Ui& u, std::string_view title, Node content) {
    const float half = std::round(u.L.ui_size * 0.6f);
    return (z(node(std::move(content)) | pad(half + 6, 8, 8, 8) | border(1, u.L.ui.borders) | margin(half, 0, 0, 0) | fill_width(),
              h(label(u, title)) | pad(0, 2) | bg(u.L.ui.bg) | absolute(8, 0))).build();
}

// ── notebook tabs ───────────────────────────────────────────────────────

/// The tab row of a GtkNotebook. `bottom`: tabs under the page (the Edit
/// Network dialog puts them there), so the accent bar goes on top.
[[nodiscard]] inline Node notebook_tabs(const Ui& u, std::string_view id, const std::vector<std::string>& tabs,
                                        std::size_t active, bool bottom = false) {
    const Chrome& k = u.L.ui;
    std::vector<Node> row;
    for (std::size_t i = 0; i < tabs.size(); ++i) {
        const bool on = i == active, hov = u.hov(id, i);
        Node lbl = Node(label_c(u, tabs[i], on ? k.fg : k.fg.fade(hov ? 0.85f : 0.6f)));
        Node bar = (box() | height(3) | bg(on ? k.selected_bg : hov ? k.borders : k.selected_bg.fade(0.0f))).build();
        std::vector<Node> col;
        if (bottom) { col.push_back(std::move(bar)); col.push_back((node(std::move(lbl)) | pad(4, 12)).build()); }
        else        { col.push_back((node(std::move(lbl)) | pad(4, 12)).build()); col.push_back(std::move(bar)); }
        Node t = (v_list(std::move(col)) | align(Align::stretch)).build();
        t.style().id = node_id(id, i);
        t.style().cursor = CursorShape::pointer;
        row.push_back(std::move(t));
    }
    std::vector<Node> wrap;
    Node strip = h_list(std::move(row)).build();
    if (bottom) { wrap.push_back(hline(k.borders)); wrap.push_back(std::move(strip)); }
    else        { wrap.push_back(std::move(strip)); wrap.push_back(hline(k.borders)); }
    return (v_list(std::move(wrap)) | align(Align::stretch)).build();
}

// ── scrollbar, meter ────────────────────────────────────────────────────

/// A classic scrollbar (gtk-overlay-scrolling off, as the macOS build and
/// most GTK2-era setups show it): a 14px trough with a 1px rule on its left
/// and an 8px grey slider in it, full length when there's nothing to scroll.
/// The slider is id_of(id, 0), the trough id_of(id).
[[nodiscard]] inline Node vscrollbar(const Ui& u, const ScrollState& s, Rgb ink, Rgb trough_bg, std::string_view id = {}) {
    const float track = std::max(s.viewport.y - 6.0f, 0.0f);
    float len = track, y = 3;
    if (s.scrollable_y() && s.viewport.y > 0) {
        len = std::max(track * s.visible_fraction().y, 20.0f);
        y = 3 + (track - len) * s.progress().y;
    }
    const bool hov = !id.empty() && (u.hov(id, 0) || u.prs(id, 0));
    Node slider = (box() | size(8, len) | radius(4) | bg(ink.fade(hov ? 0.7f : 0.5f)) | absolute(3, y)).build();
    if (!id.empty()) slider.style().id = node_id(id, 0);
    Node bar = (z(box() | width(14) | fill_height() | bg(trough_bg) | border(1, ink.fade(0.08f)), std::move(slider))
                | width(14) | fill_height()).build();
    if (!id.empty()) bar.style().id = node_id(id);
    return bar;
}

/// GTK4's overlay scroll indicator: a thin pill over the right edge, only
/// while there is something to scroll. alpha(fg, .35), .55 hovered.
[[nodiscard]] inline Node vscroll_indicator(const Ui& u, const ScrollState& s, Rgb ink, std::string_view id = {}) {
    if (!s.scrollable_y() || s.viewport.y <= 0) return gap_box(0, 0);
    const float track = s.viewport.y - 4;
    const float len = std::max(track * s.visible_fraction().y, 24.0f);
    const float y = 2 + (track - len) * s.progress().y;
    const bool hov = !id.empty() && u.hov(id);
    Node bar = (box() | size(hov ? 8.0f : 4.0f, len) | pill | bg(ink.fade(hov ? 0.55f : 0.35f))
                | absolute(s.viewport.x - (hov ? 10.0f : 6.0f), y)).build();
    if (!id.empty()) bar.style().id = node_id(id);
    return bar;
}

/// A network meter: a 4px bar in a trough of alpha(fg, .12), radius 2,
/// margin 2px 4px. The lag meter is the accent, the throttle meter #e5a50a.
[[nodiscard]] inline Node meter(const Ui& u, float fraction, bool throttle) {
    const Chrome& k = u.L.ui;
    fraction = std::clamp(fraction, 0.0f, 1.0f);
    return (z(box() | height(4) | fill_width() | radius(2) | bg(k.fg.fade(0.12f)),
              box() | size(pct(fraction * 100.0f), px(4)) | radius(2) | bg(throttle ? k.throttle : k.selected_bg)
                    | absolute(0, 0))
            | margin(2, 4) | fill_width()).build();
}

}  // namespace ircpp
