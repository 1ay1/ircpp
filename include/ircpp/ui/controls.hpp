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
#include "paint.hpp"
#include <ircpp/irc/format.hpp>
#include "base.hpp"

#include <mayag/widget/virtual_list.hpp>

#include <optional>

namespace ircpp::ui {

inline constexpr std::size_t no_index = static_cast<std::size_t>(-1);
/// parts of a compound control that aren't an option index (as mayag's)
inline constexpr std::size_t part_dec  = 1u << 20;
inline constexpr std::size_t part_inc  = part_dec + 1;
inline constexpr std::size_t part_menu = part_dec + 2;

/// A spin button's arrow: id_of(id + "+", i) (up) or id_of(id + "-", i) (down),
/// so spins that share an id with an index keep their arrows apart.
[[nodiscard]] inline std::uint64_t spin_arrow(std::string_view id, bool up, std::size_t i = no_index) {
    const std::string k = std::string{id} + (up ? "+" : "-");
    return i == no_index ? node_id(k) : node_id(k, i);
}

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
    float min_height  = -1;      ///< the content's; -1: the theme's button height
    std::optional<Node> icon{};  ///< drawn before the label
};

[[nodiscard]] inline Node button_face(const Ui& u, Node content, bool hov, bool down, const ButtonOpts& o) {
    const float mh = o.min_height < 0 ? u.L.skin->control_h : o.min_height + 2 * o.pad_y + 2;
    Node n = (h(std::move(content)) | center | pad(o.pad_y, o.pad_x) | min_size(o.min_width, mh)
              | radius(u.L.r(u.L.skin->radius))).build();
    if (o.flat && !hov && !down && !o.checked) return n;
    return paint::button(u.L, std::move(n), paint::state_of(o.sensitive, hov, down || o.checked),
                         o.is_default, o.destructive);
}

[[nodiscard]] inline Node button(const Ui& u, std::string_view id, std::string_view text_,
                                 ButtonOpts o = {}, std::size_t i = no_index) {
    const auto id64 = detail::nid(id, i);
    const bool hov = o.sensitive && u.hovered(id64), down = o.sensitive && u.pressed(id64);
    const Rgb ink = !o.sensitive ? u.L.ui.dim
                 : o.destructive ? colors::white
                 : o.is_default && u.L.modern() ? u.L.ui.selected_fg : u.L.ui.fg;
    std::vector<Node> kids;
    if (o.icon) kids.push_back(std::move(*o.icon));
    if (!text_.empty()) kids.push_back(Node(label_c(u, text_, ink)));
    Node face = button_face(u, (h_list(std::move(kids), 4) | align(Align::center)).build(), hov, down || o.checked, o);
    if (o.sensitive) {
        face.style().id = id64;
        face.style().cursor = CursorShape::arrow;
    }
    return face;
}

/// GtkButtonBox SPREAD: a homogeneous row, every button at least 85px and
/// centred in its equal share. Buttons: id_of(id, i).
[[nodiscard]] inline Node spread_buttons(const Ui& u, std::string_view id, const std::vector<std::string>& labels,
                                         const std::vector<bool>& sensitive = {}, float margin_px = 5) {
    std::vector<Node> slots;
    for (std::size_t i = 0; i < labels.size(); ++i) {
        const bool sens = i >= sensitive.size() || sensitive[i];
        slots.push_back((h(node(button(u, id, labels[i], {.sensitive = sens, .min_width = 85}, i))) | center | grow(1, 1)).build());
    }
    return (h_list(std::move(slots)) | pad(margin_px) | fill_width()).build();
}

/// A tooltip: GTK2's yellow note with a black edge, or the flat GTK3 one.
[[nodiscard]] inline Node tooltip(const Ui& u, std::string_view text_) {
    return paint::tooltip(u.L, (h(text_owned(std::string{text_}) | font(u.L.ui_size) | fg(u.L.ui.tooltip_fg)
                                  | wrap_text | max_size(360, 2000))).build());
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
    bool  bare      = false;   ///< no frame: just the text on its fill (a flush input bar)
    float width     = 0;       ///< 0: grow
    int   caret     = -1;      ///< caret after this many bytes; -1: the end
    int   sel_from  = -1;      ///< a selection [sel_from, sel_to) in bytes
    int   sel_to    = -1;
    float shift     = 0;       ///< the text scrolled this far left, so the caret stays in view
    bool  caret_on  = true;    ///< the blinking caret's phase
    int   caret_shape = 1;     ///< 0 a block over the character, 1 a bar before it, 2 a line under it
    /// where the caret goes at each byte of the value, from the text's left
    /// edge, written as the entry is laid out (so a press can be turned into
    /// a caret position); must live in the model
    std::vector<float>* xs = nullptr;
    /// misspelled words [from, to) in bytes: COL_SPELL's wavy underline
    std::vector<std::pair<int, int>> misspelled{};
};

namespace detail {
/// PANGO_UNDERLINE_ERROR: a 2px-period zigzag, 1px thick, under a word
[[nodiscard]] inline Node squiggle(float w, Rgb c) {
    std::vector<Node> bits;
    for (float x = 0; x + 1 < w; x += 2)
        bits.push_back((box() | size(2, 1) | bg(c) | margin(static_cast<int>(x / 2) % 2 == 0 ? 0.0f : 1.0f, 0, 0, 0)).build());
    return (h_list(std::move(bits)) | align(Align::start) | size(w, 2)).build();
}
}  // namespace detail

[[nodiscard]] inline Node entry(const Ui& u, std::string_view id, std::string_view value,
                                EntryOpts o = {}, std::size_t i = no_index) {
    const Look& L = u.L;
    const auto id64 = detail::nid(id, i);
    const bool focus = o.focused || (o.sensitive && u.focused(id64));
    const bool is_input = o.input_style && L.prefs.input_style;
    const Rgb bgc = is_input ? (L.modern() ? mix(L.pal.bg(), L.pal.fg(), 0.035f) : L.pal.bg()) : L.ui.base;
    const Rgb ink = !o.sensitive ? L.ui.dim : is_input ? L.pal.fg() : L.ui.text;
    const float fs = is_input ? L.text_size : L.ui_size;

    std::string shown = o.password ? std::string(static_cast<std::size_t>(utf8_len(value)), '*')
                                   : std::string{value};
    if (o.xs != nullptr) {
        auto& xs = *o.xs;
        xs.assign(value.size() + 1, 0.0f);
        int chars = 0;
        for (std::size_t b = 1; b <= value.size(); ++b) {
            const bool boundary = b == value.size() || (static_cast<unsigned char>(value[b]) & 0xC0) != 0x80;
            if (!boundary) { xs[b] = xs[b - 1]; continue; }
            ++chars;
            xs[b] = o.password ? u.advance(std::string(static_cast<std::size_t>(chars), '*'), fs, false)
                               : u.advance(value.substr(0, b), fs, false);
        }
    }
    std::vector<Node> kids;
    if (shown.empty() && !o.placeholder.empty() && !focus) {
        kids.push_back((text_owned(o.placeholder) | font(fs) | fg(L.ui.dim)).build());
    } else {
        const std::size_t n = shown.size();
        const auto clampi = [&](int x) { return x < 0 ? n : std::min(n, static_cast<std::size_t>(x)); };
        const std::size_t at = clampi(o.caret);
        std::size_t s0 = 0, s1 = 0;
        if (!o.password && o.sel_from >= 0 && o.sel_to >= 0 && o.sel_from != o.sel_to) {
            s0 = clampi(std::min(o.sel_from, o.sel_to));
            s1 = clampi(std::max(o.sel_from, o.sel_to));
        }
        // cut the text wherever its look changes: the caret (and the
        // character a block or underline caret covers), the selection, a
        // misspelled word
        const bool caret_shown = focus && s1 == s0;
        std::size_t at_end = at;   // the character under the caret ends here
        if (at < n) { at_end = at + 1; while (at_end < n && (static_cast<unsigned char>(shown[at_end]) & 0xC0) == 0x80) ++at_end; }
        std::vector<std::size_t> cuts{0, n, at, at_end, s0, s1};
        if (!o.password)
            for (auto [a, b] : o.misspelled) { cuts.push_back(clampi(a)); cuts.push_back(clampi(b)); }
        std::sort(cuts.begin(), cuts.end());
        cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
        const float line_h = fs + 2;
        const auto run = [&](std::size_t a, std::size_t b) {
            const bool sel = a >= s0 && b <= s1 && s1 > s0;
            const bool under_caret = caret_shown && o.caret_on && o.caret_shape != 1 && a == at && b == at_end;
            bool bad = false;
            if (!o.password)
                for (auto [x, y] : o.misspelled) bad |= static_cast<int>(a) >= x && static_cast<int>(b) <= y;
            std::string s = shown.substr(a, b - a);
            const float w = u.advance(s, fs, is_input);
            const bool block = under_caret && o.caret_shape == 0;
            auto t = text_owned(std::move(s)) | font(fs) | fg(sel ? L.ui.selected_fg : block ? bgc : ink) | rigid;
            Node tn = is_input ? Node(std::move(t) | monospace) : Node(std::move(t));
            if (sel) tn.style().fill = solid_fill(focus ? L.ui.selected_bg : L.ui.fg.fade(0.25f));
            if (block) tn.style().fill = solid_fill(ink);
            if (under_caret && o.caret_shape == 2)
                return (z(node(std::move(tn)), node(box() | size(w, 2) | bg(ink)) | absolute(0, line_h - 1))).build();
            if (!bad || sel) return tn;
            return (z(node(std::move(tn)), node(detail::squiggle(w, L.pal[COL_SPELL])) | absolute(0, std::round(fs * 1.2f)))).build();
        };
        // the caret past the last character: a bar, or a block / line a character wide
        const auto end_caret = [&] {
            const Rgb c = o.caret_on ? ink : ink.fade(0.0f);
            if (o.caret_shape == 1) return (box() | size(1, line_h) | bg(c)).build();
            const float cw = std::max(u.advance("0", fs, is_input), 4.0f);
            if (o.caret_shape == 0) return (box() | size(cw, line_h) | bg(c)).build();
            return (v(box() | size(cw, line_h - 2), box() | size(cw, 2) | bg(c))).build();
        };
        for (std::size_t k = 0; k + 1 < cuts.size(); ++k) {
            if (caret_shown && o.caret_shape == 1 && cuts[k] == at) kids.push_back(end_caret());   // the bar
            kids.push_back(run(cuts[k], cuts[k + 1]));
        }
        if (caret_shown && at == n) kids.push_back(end_caret());
    }
    std::vector<Node> row;
    Node line = (h_list(std::move(kids)) | align(Align::center)).build();
    if (o.shift > 0) line.style().layout.margin.left = -o.shift;
    row.push_back((h(node(std::move(line))) | align(Align::center) | grow() | min_size(0, 0) | clip).build());
    if (o.error) row.push_back(error_icon(14));
    Node n = (h_list(std::move(row), 4) | align(Align::center) | pad(0, L.modern() && is_input ? 10.0f : 5.0f)
              | min_size(0, is_input ? (L.modern() ? L.skin->control_h + 6 : 24.0f) : L.skin->control_h - (L.gtk2() ? 0.0f : 1.0f))).build();
    Node e = o.bare ? (node(std::move(n)) | bg(bgc)).build() : paint::field(L, std::move(n), bgc, focus && !is_input, o.sensitive, is_input);
    if (o.width > 0) e.style().layout.width = px(o.width);
    else { e.style().layout.grow = 1.0f; e.style().layout.shrink = 1.0f; }
    if (o.sensitive) { e.style().id = id64; e.style().cursor = CursorShape::text; }   // a disabled entry keeps the arrow
    return e;
}

// ── check and radio ─────────────────────────────────────────────────────

[[nodiscard]] inline Node check_box(const Ui& u, bool on, bool hov, bool sensitive, bool radio) {
    return paint::indicator(u.L, on, hov, sensitive, radio);
}

[[nodiscard]] inline Node check(const Ui& u, std::string_view id, bool on, std::string_view caption,
                                bool sensitive = true, std::size_t i = no_index, bool radio = false) {
    const auto id64 = detail::nid(id, i);
    const bool hov = sensitive && u.hovered(id64);
    std::vector<Node> kids;
    kids.push_back(check_box(u, on, hov, sensitive, radio));
    if (!caption.empty()) kids.push_back(Node(label_c(u, caption, sensitive ? u.L.ui.fg : u.L.ui.dim)));
    Node n = (h_list(std::move(kids), 7) | align(Align::center) | pad(2, 0)).build();
    if (sensitive) { n.style().id = id64; n.style().cursor = CursorShape::arrow; }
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
    if (u.L.gtk2()) {
        // GTK2: the entry, then the up and down arrows stacked in button bevels
        const float hh = u.L.skin->control_h;
        const auto part = [&](char dir, std::size_t which) {
            const std::uint64_t pid = spin_arrow(id, which == part_inc, i);
            const bool hov = sensitive && u.hovered(pid), down = sensitive && u.pressed(pid);
            Node a = (node(paint::arrow(u.L, dir, ink, 9)) | center | width(17) | grow(1, 1)).build();
            Node b = paint::button(u.L, std::move(a), paint::state_of(sensitive, hov, down));
            b.style().corners = Corners{0};
            if (sensitive) { b.style().id = pid; b.style().cursor = CursorShape::arrow; }
            return b;
        };
        Node text_part = (h(text_owned(std::string{value}) | font(u.L.ui_size) | fg(ink)) | align(Align::center)
                          | pad(0, 5) | min_size(u.L.ui_size * 3, 0) | grow()).build();
        Node n = paint::field(u.L, (h(node(std::move(text_part)), v(node(part('u', part_inc)), node(part('d', part_dec))) | width(17))
                                    | height(hh) | clip).build(),
                              k.base, u.focused(id64), sensitive);
        if (sensitive) n.style().id = id64;
        return n;
    }
    const auto part = [&](const char* g, std::size_t which) {
        const std::uint64_t pid = spin_arrow(id, which == part_inc, i);
        const bool hov = sensitive && u.hovered(pid);
        Node b = (h(text_owned(g) | glyph_size(10) | fg(ink)) | center | size(14, 22)
                  | bg(hov ? k.fg.fade(0.08f) : k.base)).build();
        if (sensitive) { b.style().id = pid; b.style().cursor = CursorShape::arrow; }
        return b;
    };
    if (u.L.modern()) {
        // a stepper: the value, then − and + in the same rounded field
        const float hh = u.L.skin->control_h;
        const auto step = [&](const char* g, std::size_t which) {
            const std::uint64_t pid = spin_arrow(id, which == part_inc, i);
            const bool hov = sensitive && u.hovered(pid), down = sensitive && u.pressed(pid);
            Node b = (h(text_owned(g) | glyph_size(13) | fg(ink)) | center | size(26, hh - 2)
                      | bg(down ? k.fg.fade(0.12f) : hov ? k.fg.fade(0.06f) : k.base.fade(0.0f))).build();
            if (sensitive) { b.style().id = pid; b.style().cursor = CursorShape::arrow; }
            return b;
        };
        Node n = (h(h(text_owned(std::string{value}) | font(u.L.ui_size) | fg(ink)) | align(Align::center)
                        | pad(0, 10) | min_size(u.L.ui_size * 3, 0) | grow(),
                    box() | size(1, hh - 12) | bg(paint::hair(u.L, 0.12f)), step("\u2212", part_dec),
                    box() | size(1, hh - 12) | bg(paint::hair(u.L, 0.12f)), step("+", part_inc))
                  | align(Align::center) | height(hh) | bg(k.base) | border(1, paint::hair(u.L, 0.16f))
                  | radius(u.L.r(u.L.skin->radius)) | clip).build();
        if (sensitive) n.style().id = id64;
        return n;
    }
    Node n = (h(h(text_owned(std::string{value}) | font(u.L.ui_size) | fg(ink)) | align(Align::center)
                    | pad(0, 5) | min_size(u.L.ui_size * 3, 0) | grow(),
                box() | size(1, 22) | bg(k.borders), part("\u2212", part_dec),
                box() | size(1, 22) | bg(k.borders), part("+", part_inc))
              | min_size(0, 24) | bg(k.base) | border(1, u.focused(id64) ? k.selected_bg : k.borders)
              | radius(2) | clip).build();
    if (sensitive) n.style().id = id64;
    return n;
}

/// A combo box: the button look with the value and an arrow (GTK2 puts an
/// etched rule between them).
[[nodiscard]] inline Node combo(const Ui& u, std::string_view id, std::string_view value,
                                bool sensitive = true, float width_px = 0, std::size_t i = no_index) {
    const auto id64 = detail::nid(id, i);
    const bool hov = sensitive && u.hovered(id64);
    const Rgb ink = sensitive ? u.L.ui.fg : u.L.ui.dim;
    Node content = u.L.gtk2()
        ? (h(label_c(u, value, ink) | grow(), node(paint::separator(u.L, true)) | height(u.L.skin->control_h - 10),
             node(paint::arrow(u.L, 'd', ink, 12)))
           | gap(5) | align(Align::center) | grow()).build()
        : (h(label_c(u, value, ink) | grow() | min_size(0, 0),
             node(u.L.modern() ? chevron('d', ink.fade(0.55f), 14) : arrow_icon('d', ink, 14)))
           | gap(6) | align(Align::center) | grow()).build();
    ButtonOpts o{.sensitive = sensitive, .pad_x = u.L.modern() ? 10.0f : 6.0f};
    Node b = button_face(u, std::move(content), hov, sensitive && u.pressed(id64), o);
    if (width_px > 0) b.style().layout.width = px(width_px);
    if (sensitive) { b.style().id = id64; b.style().cursor = CursorShape::arrow; }
    return b;
}

// ── frame, separator, section ───────────────────────────────────────────

/// A switch: the modern on/off control (a check box elsewhere). The whole
/// track is id_of(id, i).
[[nodiscard]] inline Node switch_(const Ui& u, std::string_view id, bool on, bool sensitive = true, std::size_t i = no_index) {
    const auto id64 = detail::nid(id, i);
    const bool hov = sensitive && u.hovered(id64);
    if (!u.L.modern()) return check(u, id, on, {}, sensitive, i);
    const Chrome& k = u.L.ui;
    constexpr float w = 38, hh = 22, knob = 18;
    const Rgb track = on ? (hov ? lighten(k.selected_bg, 0.05f) : k.selected_bg) : k.fg.fade(hov ? 0.26f : 0.2f);
    Node n = (z(box() | size(w, hh) | radius(u.L.r(999)) | bg(track),
                box() | size(knob, knob) | radius(u.L.r(999)) | bg(colors::white) | shadow(2, colors::black.fade(0.25f), {0, 1})
                    | absolute(on ? w - knob - 2 : 2.0f, 2))
              | size(w, hh)).build();
    if (!sensitive) n = (node(std::move(n)) | opacity(0.45f)).build();
    else {
        if (on) n = paint::neon(u.L, std::move(n), k.selected_bg, 0.8f);
        n.style().id = id64;
        n.style().cursor = CursorShape::arrow;
    }
    return n;
}

[[nodiscard]] inline Node vscroll_indicator(const Ui& u, const ScrollState& s, Rgb ink, std::string_view id);

/// The list a dropdown opens: its choices under the button, the chosen one
/// ticked, `hover` lit. Rows: id_of(id, i); more than `rows` scroll (the
/// state is u.scroll_for(id): the wheel reaches it as id + "-area").
[[nodiscard]] inline Node dropdown_list(const Ui& u, std::string_view id, const std::vector<std::string>& choices,
                                        std::string_view chosen, float width_px, int hover = -1, int rows = 10) {
    const Look& L = u.L;
    const Chrome& k = L.ui;
    const float row_h = std::round(L.ui_size * 1.25f) + 10;
    std::vector<Node> items;
    for (std::size_t i = 0; i < choices.size(); ++i) {
        const bool hot = u.hov(id, i) || static_cast<int>(i) == hover, on = choices[i] == chosen;
        const Rgb ink = hot ? k.selected_fg : k.fg;
        Node mark = on ? Node(text<"\u2713"> | glyph_size(12) | bold | fg(hot ? ink : k.selected_bg)) : gap_box(0, 0);
        Node r = (h(h(node(std::move(mark))) | center | width(18), label_c(u, choices[i], ink) | grow() | min_size(0, 0))
                  | gap(4) | align(Align::center) | pad(0, 8, 0, 6) | height(row_h) | fill_width()).build();
        r = paint::menu_item(L, std::move(r), hot);
        r.style().id = node_id(id, i);
        r.style().cursor = CursorShape::arrow;
        items.push_back(std::move(r));
    }
    const ScrollState* sc = u.scroll_for(id);
    const bool scrolls = sc != nullptr && static_cast<int>(choices.size()) > rows;
    Node list = (v_list(std::move(items)) | fill_width()).build();
    if (scrolls) {
        const float hh = static_cast<float>(rows) * row_h;
        Node area = (node(std::move(list)) | scroll(*sc) | height(hh) | fill_width() | clip).build();
        area.style().id = node_id(std::string{id} + "-area");
        list = (z(node(std::move(area)), node(vscroll_indicator(u, *sc, k.fg, {}))) | height(hh) | fill_width()).build();
    }
    return paint::menu_box(L, (v(node(std::move(list))) | pad(L.modern() ? 5.0f : 1.0f) | width(width_px)).build());
}

/// Keep row `i` of dropdown `id` in view (after the keys move the choice).
inline void dropdown_reveal(ScrollState& s, int i, float ui_size) {
    const float row_h = std::round(ui_size * 1.25f) + 10, y = static_cast<float>(i) * row_h;
    if (s.viewport.y <= 0) { s.offset.y = std::max(0.0f, y - 3 * row_h); return; }
    if (y < s.offset.y) s.offset.y = y;
    else if (y + row_h > s.offset.y + s.viewport.y) s.offset.y = y + row_h - s.viewport.y;
}

/// GtkFrame (shadow in / etched): a square 1px @borders box.
[[nodiscard]] inline Node frame(const Ui& u, Node content) {
    if (u.L.modern()) return (node(std::move(content)) | border(1, paint::hair(u.L, 0.12f)) | radius(u.L.r(u.L.skin->radius)) | clip).build();
    return (node(std::move(content)) | border(1, u.L.ui.borders) | radius(0) | clip).build();
}

/// A frame whose label sits in its top edge.
[[nodiscard]] inline Node labeled_frame(const Ui& u, std::string_view title, Node content) {
    const float half = std::round(u.L.ui_size * 0.6f);
    return (z(node(std::move(content)) | pad(half + 6, 8, 8, 8) | border(1, u.L.ui.borders) | margin(half, 0, 0, 0) | fill_width(),
              h(label(u, title)) | pad(0, 2) | bg(u.L.ui.bg) | absolute(8, 0))).build();
}

// ── notebook tabs ───────────────────────────────────────────────────────

namespace detail {
/// GTK2 tabs: boxes with rounded outer corners; the current one is the page's
/// colour, taller, and open towards the page.
[[nodiscard]] inline Node boxed_tabs(const Ui& u, std::string_view id, const std::vector<std::string>& tabs,
                                     std::size_t active, bool bottom) {
    const Look& L = u.L;
    const Rgb rule = L.shade(0.665f);
    const float r = L.skin->radius, tab_h = std::round(L.ui_size * 1.25f) + 11;
    // every cell is its tab over (or under) a stretch of the page's top rule;
    // the current tab's stretch is the page colour, so it opens into the page
    const auto rule_under = [&](Rgb c) { return (box() | height(1) | bg(c)).build(); };
    const auto column = [&](Node top, Node bot) {
        return (v(node(std::move(top)), node(std::move(bot))) | align(Align::stretch)).build();
    };
    std::vector<Node> row;
    const auto lead = [&] { return (box() | width(2) | height(tab_h)).build(); };
    row.push_back(bottom ? column(rule_under(rule), lead()) : column(lead(), rule_under(rule)));
    for (std::size_t i = 0; i < tabs.size(); ++i) {
        const bool on = i == active, hov = !on && u.hov(id, i);
        const Rgb fill = on ? L.ui.bg : hov ? L.shade(0.98f) : L.shade(0.9f);
        const float hh = on ? tab_h : tab_h - 2;
        Node t = (h(label_c(u, tabs[i], L.ui.fg)) | center | pad(0, 10) | height(hh)
                  | radius(bottom ? 0.0f : r, bottom ? 0.0f : r, bottom ? r : 0.0f, bottom ? r : 0.0f)
                  | linear_gradient(bottom ? shade(fill, 0.97f) : shade(fill, on ? 1.04f : 1.02f),
                                    bottom ? shade(fill, on ? 1.04f : 1.02f) : shade(fill, 0.97f))
                  | border(1, rule)).build();
        if (on)   // hide the tab's own edge on the page side
            t = (z(node(std::move(t)), box() | size(pct(100), px(1)) | bg(L.ui.bg) | absolute(0, bottom ? 0.0f : hh - 1))).build();
        Node face = (v(node(std::move(t))) | justify(bottom ? Justify::start : Justify::end) | height(tab_h)).build();
        Node cell = bottom ? column(rule_under(on ? L.ui.bg : rule), std::move(face))
                           : column(std::move(face), rule_under(on ? L.ui.bg : rule));
        cell.style().id = node_id(id, i);
        cell.style().cursor = CursorShape::arrow;
        row.push_back(std::move(cell));
    }
    Node rest = (box() | height(tab_h)).build();
    row.push_back((bottom ? column(rule_under(rule), std::move(rest)) : column(std::move(rest), rule_under(rule))) );
    row.back().style().layout.grow = 1;
    return (h_list(std::move(row)) | fill_width()).build();
}
}  // namespace detail

/// The tab row of a notebook. `bottom`: tabs under the page.
[[nodiscard]] inline Node notebook_tabs(const Ui& u, std::string_view id, const std::vector<std::string>& tabs,
                                        std::size_t active, bool bottom = false) {
    if (u.L.gtk2()) return detail::boxed_tabs(u, id, tabs, active, bottom);
    const Chrome& k = u.L.ui;
    if (u.L.modern()) {
        // a segmented control: the tabs in a sunken pill, the current one raised
        std::vector<Node> segs;
        for (std::size_t i = 0; i < tabs.size(); ++i) {
            const bool on = i == active, hov = !on && u.hov(id, i);
            const bool lit = on && u.L.glow() > 0.0f;
            Node t = (h(label_c(u, tabs[i], lit ? k.selected_fg : on ? k.fg : k.fg.fade(hov ? 0.9f : 0.7f))) | center | pad(5, 14)
                      | radius(u.L.r(u.L.skin->radius - 1))
                      | bg(lit ? k.selected_bg : on ? paint::raised(u.L) : hov ? k.fg.fade(0.05f) : k.bg.fade(0.0f))).build();
            if (lit) t = paint::neon(u.L, std::move(t), k.selected_bg, 0.8f);
            else if (on) t = (node(std::move(t)) | shadow(2, paint::drop(u.L, 0.12f), {0, 1})).build();
            t.style().id = node_id(id, i);
            t.style().cursor = CursorShape::arrow;
            segs.push_back(std::move(t));
        }
        return (h(h_list(std::move(segs), 2) | pad(3) | radius(u.L.r(u.L.skin->radius + 2)) | bg(k.fg.fade(u.L.dark ? 0.08f : 0.06f)))
                | justify(Justify::center) | pad(bottom ? 8.0f : 0.0f, 0, bottom ? 0.0f : 8.0f, 0) | fill_width()).build();
    }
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
        t.style().cursor = CursorShape::arrow;
        row.push_back(std::move(t));
    }
    std::vector<Node> wrap;
    Node strip = h_list(std::move(row)).build();
    if (bottom) { wrap.push_back(hline(k.borders)); wrap.push_back(std::move(strip)); }
    else        { wrap.push_back(std::move(strip)); wrap.push_back(hline(k.borders)); }
    return (v_list(std::move(wrap)) | align(Align::stretch)).build();
}

// ── scrollbar, meter ────────────────────────────────────────────────────

/// Where a vertical scrollbar's parts are, in px from the top of its trough
/// node (GTK2: between the steppers; flat: the whole bar). Painting and the
/// pointer both use it, so a press lands on what was drawn.
struct ScrollbarGeom {
    float track_y = 0, track_len = 0;   ///< where the slider can travel
    float thumb_y = 0, thumb_len = 0;   ///< the slider, in trough px
};

[[nodiscard]] inline ScrollbarGeom scrollbar_geom(const Look& L, const ScrollState& s) {
    ScrollbarGeom g;
    if (L.gtk2()) {
        const float w = L.skin->scrollbar_w;
        g.track_y = 0;
        g.track_len = std::max(s.viewport.y - 2 * w, 0.0f);
        g.thumb_len = g.track_len;
        if (s.scrollable_y() && s.viewport.y > 0) {
            g.thumb_len = std::min(std::max(g.track_len * s.visible_fraction().y, 21.0f), g.track_len);
            g.thumb_y = (g.track_len - g.thumb_len) * s.progress().y;
        }
        return g;
    }
    g.track_y = 3;
    g.track_len = std::max(s.viewport.y - 6.0f, 0.0f);
    g.thumb_len = g.track_len;
    g.thumb_y = 3;
    if (s.scrollable_y() && s.viewport.y > 0) {
        g.thumb_len = std::min(std::max(g.track_len * s.visible_fraction().y, 20.0f), g.track_len);
        g.thumb_y = 3 + (g.track_len - g.thumb_len) * s.progress().y;
    }
    return g;
}

/// The parts of a scrollbar the pointer can press.
enum class ScrollPart : std::uint8_t { thumb, trough, up, down };

/// Which part of the scrollbar `id` a node is (nullopt: none of it).
[[nodiscard]] inline std::optional<ScrollPart> scroll_part(std::uint64_t node, std::string_view id) {
    if (node == node_id(id)) return ScrollPart::trough;
    if (node == node_id(id, 0)) return ScrollPart::thumb;
    if (node == node_id(id, 1)) return ScrollPart::up;
    if (node == node_id(id, 2)) return ScrollPart::down;
    return std::nullopt;
}

/// A press on a scrollbar: a stepper moves a line, the trough a page toward
/// the pointer (GTK2) or the slider jumps there (flat bars, as GTK3 warps),
/// and the slider is grabbed where it is. `local_y`: from the pressed node.
inline void scrollbar_press(const Look& L, ScrollState& s, ScrollPart part, float local_y, float line) {
    s.offset.y = std::clamp(s.offset.y, 0.0f, s.max_offset.y);   // "stuck to the bottom" is a huge offset
    const ScrollbarGeom g = scrollbar_geom(L, s);
    switch (part) {
        case ScrollPart::up:   s.scroll_by({0, line}); break;
        case ScrollPart::down: s.scroll_by({0, -line}); break;
        case ScrollPart::trough: {
            const float page = std::max(s.viewport.y - line, line);
            if (L.gtk2()) {
                if (local_y < g.thumb_y) s.scroll_by({0, page});
                else if (local_y > g.thumb_y + g.thumb_len) s.scroll_by({0, -page});
            } else if (const float span = g.track_len - g.thumb_len; span > 0) {
                const float at = std::clamp((local_y - g.track_y - g.thumb_len / 2) / span, 0.0f, 1.0f);
                s.scroll_to({s.offset.x, at * s.max_offset.y});
            }
            break;
        }
        case ScrollPart::thumb: break;
    }
    s.grab_offset = s.offset;
}

/// The pointer, holding the slider, has come `travel_y` px since the press.
inline void scrollbar_drag(const Look& L, ScrollState& s, ScrollPart part, float travel_y) {
    if (part != ScrollPart::thumb && (part != ScrollPart::trough || L.gtk2())) return;
    const ScrollbarGeom g = scrollbar_geom(L, s);
    const float span = g.track_len - g.thumb_len;
    if (span <= 0 || s.max_offset.y <= 0) return;
    s.scroll_to({s.offset.x, s.grab_offset.y + travel_y * (s.max_offset.y / span)});
}

namespace detail {
/// GTK2's scrollbar: stepper buttons at both ends, a sunken trough, and a
/// bevelled slider (tinted with the accent when the skin colorizes it)
/// carrying three grip lines.
[[nodiscard]] inline Node gtk2_vscrollbar(const Ui& u, const ScrollState& s, std::string_view id) {
    const Look& L = u.L;
    const float w = L.skin->scrollbar_w;
    const ScrollbarGeom g = scrollbar_geom(L, s);
    const float len = g.thumb_len, y = g.thumb_y;
    const bool live = s.scrollable_y();
    const bool hov = !id.empty() && live && (u.hov(id, 0) || u.prs(id, 0));
    const Rgb tint = L.skin->colorize_scrollbar ? L.ui.selected_bg : L.ui.bg;
    const Rgb fill = !live ? L.ui.bg : u.prs(id, 0) ? shade(tint, 0.95f) : hov ? shade(tint, 1.08f) : tint;
    const Rgb e = L.skin->colorize_scrollbar && live ? shade(tint, 0.6f) : paint::edge(L, live);
    std::vector<Node> grips;
    for (int k = 0; k < 3; ++k)
        grips.push_back((v(box() | size(7, 1) | bg(shade(fill, 0.75f)), box() | size(7, 1) | bg(shade(fill, 1.2f)))).build());
    Node slider = (v_list(std::move(grips), 1) | center | size(w, len) | radius(L.skin->radius)
                   | linear_gradient(shade(fill, 1.08f), shade(fill, 0.94f), {0, 0}, {1, 0}) | border(1, e)
                   | inner_shadow(0, colors::white.fade(0.35f), {1, 1}) | absolute(0, y)).build();
    if (!id.empty()) slider.style().id = node_id(id, 0);
    const auto stepper = [&](char dir, std::size_t part, bool sensitive) {
        const bool sh = sensitive && !id.empty() && u.hov(id, part), sp = sensitive && !id.empty() && u.prs(id, part);
        Node b = paint::button(L, (h(node(paint::arrow(L, dir, sensitive ? L.ui.fg : L.ui.dim, 10))) | center | size(w, w)).build(),
                               paint::state_of(sensitive, sh, sp));
        if (!id.empty()) b.style().id = node_id(id, part);
        return b;
    };
    Node trough = (z(box() | size(pct(100), pct(100)) | bg(L.shade(0.88f)) | border(1, L.shade(0.7f)), std::move(slider))
                   | width(w) | grow(1, 1) | min_size(0, 0)).build();
    if (!id.empty()) trough.style().id = node_id(id);
    return (v(node(stepper('u', 1, live && !s.at_top())), node(std::move(trough)), node(stepper('d', 2, live && !s.at_bottom())))
            | width(w) | fill_height()).build();
}
}  // namespace detail

/// A classic scrollbar (gtk-overlay-scrolling off): GTK2's stepper bar, or
/// a 14px trough with an 8px grey slider. The slider is id_of(id, 0), the
/// trough id_of(id), GTK2's steppers id_of(id, 1) and id_of(id, 2).
[[nodiscard]] inline Node vscrollbar(const Ui& u, const ScrollState& s, Rgb ink, Rgb trough_bg, std::string_view id = {}) {
    if (u.L.gtk2()) return detail::gtk2_vscrollbar(u, s, id);
    const ScrollbarGeom g = scrollbar_geom(u.L, s);
    const bool hov = !id.empty() && (u.hov(id, 0) || u.prs(id, 0) || u.hov(id));
    if (u.L.modern()) {
        // a thin rounded thumb in an invisible track; it widens under the pointer
        const float w = u.L.skin->scrollbar_w, tw = hov ? 7.0f : 5.0f;
        Node slider = (box() | size(tw, g.thumb_len) | radius(u.L.r(999)) | bg(ink.fade(u.prs(id, 0) ? 0.6f : hov ? 0.45f : 0.28f))
                       | absolute((w - tw) / 2, g.thumb_y)).build();
        if (!id.empty()) slider.style().id = node_id(id, 0);
        Node bar = (z(box() | width(w) | fill_height() | bg(trough_bg), std::move(slider)) | width(w) | fill_height()).build();
        if (!id.empty()) bar.style().id = node_id(id);
        return bar;
    }
    Node slider = (box() | size(8, g.thumb_len) | radius(4) | bg(ink.fade(u.prs(id, 0) ? 0.8f : hov ? 0.65f : 0.45f))
                   | absolute(3, g.thumb_y)).build();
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
    Node bar = (box() | size(hov ? 8.0f : 4.0f, len) | radius(u.L.r(999)) | bg(ink.fade(hov ? 0.55f : 0.35f))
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

}  // namespace ircpp::ui
