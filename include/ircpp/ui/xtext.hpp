#pragma once
// ircpp/xtext.hpp — the chat box
//
// What it draws, in the text font (gui_text_font) on COL_BG:
//
//   12:31 ▕   alice│ the message, wrapped under itself
//   ↑ x=2         ↑ the separator, at indent - (space + 1) / 2
//         the left part ("alice", "*", "-->") right-aligned to the indent
//
//   * the indent grows to fit the widest left part: MARGIN + stamp + space +
//     nick, capped at text_max_indent (256), on a multiple of a space
//   * the thin separator (text_thin_sep) is 1px of #8e8e9f; the thick one
//     2px, dark #111 and light #fff side by side
//   * the marker line: 1px of COL_MARKER under the last line you had read
//   * selected text: COL_MARK_FG on COL_MARK_BG
//   * a link is underlined only while hovered
//   * day separators: "── Tuesday, 14 October ──", no stamp
//   * scrolled up: "↓ N new lines" in a square box 4px from the bottom right
//     (gui_jump_button), XTEXT_BG with a 1px fg/.5 edge; MARK colours hovered

#include "controls.hpp"
#include <ircpp/irc/format.hpp>

#include <algorithm>
#include <string>
#include <vector>

namespace ircpp::ui {

struct ChatLine {
    std::string stamp;        ///< already formatted ("12:31 ")
    std::string text;         ///< "left\tright", with mIRC codes
    bool day = false;         ///< a day separator: `text` is the date
    bool selected = false;
};

struct ChatState {
    std::vector<ChatLine> lines;
    int marker_after = -1;    ///< the marker line goes under this line
    int hover_url_line = -1;  ///< the line whose link the pointer is on
    int new_lines = 0;        ///< lines that came in while scrolled up
    ScrollState scroll{};     ///< offset.y huge: stuck to the bottom
    /// a drag selection, whole lines [min, max] of the two (-1: none)
    int sel_anchor = -1, sel_end = -1;
    /// where each line starts, in content px: written by xtext() as it
    /// lays the lines out, so a press can be mapped to a line
    mutable std::vector<float> tops{};

    [[nodiscard]] bool in_selection(int i) const noexcept {
        if (sel_anchor < 0 || sel_end < 0) return false;
        return i >= std::min(sel_anchor, sel_end) && i <= std::max(sel_anchor, sel_end);
    }
    /// the line at content y (from tops)
    [[nodiscard]] int line_at(float y) const noexcept {
        if (tops.empty()) return -1;
        const auto it = std::upper_bound(tops.begin(), tops.end(), y);
        const int i = static_cast<int>(it - tops.begin()) - 1;
        return std::clamp(i, 0, static_cast<int>(lines.size()) - 1);
    }
};

inline constexpr float xtext_margin = 2.0f;        // the left margin
inline constexpr float xtext_max_indent = 256.0f;  // text_max_indent

namespace detail {

[[nodiscard]] inline Rgb run_fg(const Look& L, const Run& r, Rgb dflt) {
    if (r.has_fg_rgb) return hex(r.fg_rgb);
    return r.fg >= 0 ? L.pal[r.fg] : dflt;
}
[[nodiscard]] inline bool is_url(std::string_view w) {
    return w.starts_with("http://") || w.starts_with("https://") || w.starts_with("www.") ||
           w.starts_with("irc://") || w.starts_with("ircs://");
}

/// one styled piece of text in the chat font
[[nodiscard]] inline Node chat_text(const Ui& u, std::string s, Rgb ink, std::optional<Rgb> back,
                                    const Run& r, bool link_hover) {
    auto t = text_owned(std::move(s)) | font(u.L.text_size) | monospace | fg(ink)
           | line_height(u.chat_line() / u.L.text_size) | no_ligatures;
    Node n = Node(std::move(t));
    auto& ts = n.style().text;
    if (r.bold) { ts.set |= text_bits::weight; ts.weight = FontWeight::bold; }
    if (r.italic) { ts.set |= text_bits::italic; ts.italic = true; }
    if (r.underline || link_hover) { ts.set |= text_bits::underline; ts.underline = true; }
    if (r.strike) { ts.set |= text_bits::strike; ts.strikethrough = true; }
    if (back) n.style().fill = solid_fill(*back);
    return n;
}

}  // namespace detail

/// The right-hand text of one line: one node when it is a single style
/// (most lines), else a node per word so styles can change mid-line and the
/// line still wraps word by word.
[[nodiscard]] inline Node chat_paragraph(const Ui& u, std::string_view s, bool selected, bool link_hover) {
    const Look& L = u.L;
    const Rgb dflt = selected ? L.pal.mark_fg() : L.pal.fg();
    const std::vector<Run> runs = parse_irc(s);
    std::vector<Node> words;
    for (const Run& r : runs) {
        Rgb ink = detail::run_fg(L, r, dflt);
        std::optional<Rgb> back;
        if (r.has_bg_rgb) back = hex(r.bg_rgb);
        else if (r.bg >= 0) back = L.pal[r.bg];
        if (r.reverse) { const Rgb f = ink; ink = back.value_or(L.pal.bg()); back = f; }
        if (selected) { ink = L.pal.mark_fg(); back.reset(); }
        // split into words, each keeping its trailing spaces; spaces that
        // open a run go onto the previous word, so a wrapped line never
        // starts with a blank
        std::size_t i = 0;
        if (!words.empty() && !r.text.empty() && r.text[0] == ' ' && !back
            && !words.back().style().text.underline && !words.back().style().text.strikethrough
            && !words.back().style().fill.visible()) {
            const std::size_t lead = r.text.find_first_not_of(' ');
            const std::size_t n = lead == std::string::npos ? r.text.size() : lead;
            words.back().set_text(std::string{words.back().text()} + std::string(n, ' '));
            i = n;
        }
        while (i < r.text.size()) {
            std::size_t j = r.text.find(' ', i);
            j = j == std::string::npos ? r.text.size() : r.text.find_first_not_of(' ', j);
            if (j == std::string::npos) j = r.text.size();
            std::string w = r.text.substr(i, j - i);
            const bool link = link_hover && detail::is_url(w);
            words.push_back(detail::chat_text(u, std::move(w), ink, back, r, link));
            i = j;
        }
    }
    if (words.empty()) words.push_back(Node(text<" "> | font(L.text_size) | monospace));
    return (h_list(std::move(words)) | wrap | align(Align::start) | grow(1, 1) | min_size(0, 0)).build();
}

/// The indent xtext settles on for these lines.
[[nodiscard]] inline float chat_indent(const Ui& u, const std::vector<ChatLine>& lines, float& stamp_w) {
    const float space = u.cell();
    float left = 0;
    stamp_w = 0;
    for (const ChatLine& l : lines) {
        if (l.day) continue;
        if (u.L.prefs.stamp) stamp_w = std::max(stamp_w, u.advance(l.stamp, u.L.text_size, true));
        left = std::max(left, u.advance(strip_irc(split_tab(l.text).left), u.L.text_size, true));
    }
    if (u.L.prefs.stamp) stamp_w += 2;   // the width of the stamp for now, plus 2
    float indent = xtext_margin + stamp_w + space + left;
    indent = std::min(indent, xtext_max_indent);
    return std::ceil(indent / space) * space;
}

/// How many rows a message wraps to in `width` px of the (monospace) chat
/// font: word wrap, as the paragraph does it.
[[nodiscard]] inline int chat_rows(const Ui& u, std::string_view right, float width) {
    const float cell = std::max(u.cell(), 1.0f);
    const int cols = std::max(static_cast<int>(width / cell), 1);
    const std::string s = strip_irc(right);
    int rows = 1, col = 0;
    std::size_t i = 0;
    while (i < s.size()) {
        std::size_t j = s.find(' ', i);
        j = j == std::string::npos ? s.size() : s.find_first_not_of(' ', j);
        if (j == std::string::npos) j = s.size();
        const std::string_view word = std::string_view{s}.substr(i, j - i);
        const int len = utf8_len(word);
        std::size_t trail = 0;
        while (trail < word.size() && word[word.size() - 1 - trail] == ' ') ++trail;
        const int trimmed = len - static_cast<int>(trail);
        if (col > 0 && col + trimmed > cols) { ++rows; col = 0; }
        col += len;
        while (col > cols) { ++rows; col -= cols; }
        i = j;
    }
    return rows;
}

/// The chat box. The scroll region is id_of(id); the jump button id_of(id, 1).
///
/// `s` must live in the model: the scroll node points at s.scroll. `width`
/// is the text area's width -- rows are measured before they are placed, so
/// a wrapped line has to know its width up front to get its height right
/// (0: a guess from the frame).
[[nodiscard]] inline Node xtext(const Ui& u, std::string_view id, const ChatState& s, float area_width = 0) {
    const Look& L = u.L;
    const float space = u.cell();
    float stamp_w = 0;
    const float indent = L.prefs.indent ? chat_indent(u, s.lines, stamp_w) : 0;
    const float lh = u.chat_line();
    const float area_w = (area_width > 0 ? area_width : u.c.size.x * 0.6f) - (L.overlay_scrollbars ? 0.0f : 14.0f);
    // the message column: what's right of the indent, less xtext's right margin
    const float right_w = std::max(area_w - (L.prefs.indent ? indent : 0.0f) - 8.0f, 40.0f);

    std::vector<Node> rows;
    rows.reserve(s.lines.size() + 1);
    s.tops.assign(s.lines.size(), 0.0f);
    float y = 0;
    for (std::size_t i = 0; i < s.lines.size(); ++i) {
        ChatLine l = s.lines[i];
        l.selected = l.selected || s.in_selection(static_cast<int>(i));
        s.tops[i] = y;
        const Rgb row_bg = l.selected ? L.pal.mark_bg() : L.pal.bg().fade(0.0f);
        if (l.day) {
            y += lh;
            rows.push_back((h(text_owned("\u2500\u2500 " + l.text + " \u2500\u2500") | font(L.text_size) | monospace
                              | fg(L.pal.fg().fade(0.55f)))
                            | center | height(lh) | fill_width()).build());
        } else {
            const Split sp = split_tab(l.text);
            y += lh * static_cast<float>(chat_rows(u, sp.right, right_w));
            std::vector<Node> cells;
            if (L.prefs.indent) {
                const float left_w = std::max(indent - xtext_margin - stamp_w - space, 0.0f);
                cells.push_back(gap_box(xtext_margin, 1));
                if (L.prefs.stamp)
                    cells.push_back((text_owned(l.stamp) | font(L.text_size) | monospace
                                     | fg(l.selected ? L.pal.mark_fg() : L.pal.fg()) | width(stamp_w) | height(lh)
                                     | bg(row_bg)).build());
                // the left part: right-aligned to the indent
                Node left = chat_paragraph(u, sp.left, l.selected, false);
                left.style().layout.justify = Justify::end;
                left.style().layout.grow = 0;
                left.style().layout.width = px(left_w);
                left.style().layout.wrap = false;
                left.style().clip = true;
                cells.push_back(std::move(left));
                cells.push_back(gap_box(space, 1));
            } else {
                if (L.prefs.stamp) cells.push_back(Node(text_owned(l.stamp) | font(L.text_size) | monospace | fg(L.pal.fg())));
                std::string both = std::string{sp.left} + (sp.left.empty() ? "" : " ");
                cells.push_back(chat_paragraph(u, both, l.selected, false));
            }
            Node right = chat_paragraph(u, sp.right, l.selected, static_cast<int>(i) == s.hover_url_line);
            right.style().layout.width = px(right_w);
            right.style().layout.grow = 0;
            if (l.selected) right.style().fill = solid_fill(L.pal.mark_bg());
            cells.push_back(std::move(right));
            rows.push_back((h_list(std::move(cells)) | align(Align::start) | fill_width() | min_size(0, lh)).build());
        }
        if (static_cast<int>(i) == s.marker_after && L.prefs.show_marker) {
            rows.push_back(hline(L.pal[COL_MARKER]));
            y += 1;
        }
    }

    Node text_area = (v_list(std::move(rows)) | scroll(s.scroll) | fill_both() | clip).build();
    text_area.style().id = node_id(id);

    std::vector<Node> layers;
    layers.push_back(std::move(text_area));
    // the separator, the whole height of the box
    if (L.prefs.indent && L.prefs.show_sep) {
        const float x = indent - std::floor((space + 1) / 2);
        if (L.prefs.thin_sep)
            layers.push_back((box() | size(px(1), pct(100)) | bg(hex(0x8e8e9f)) | absolute(x, 0)).build());
        else
            layers.push_back((h(box() | width(1) | fill_height() | bg(hex(0x111111)),
                                box() | width(1) | fill_height() | bg(hex(0xffffff)))
                              | size(px(2), pct(100)) | absolute(x - 1, 0)).build());
    }
    if (L.overlay_scrollbars) layers.push_back(vscroll_indicator(u, s.scroll, L.pal.fg()));
    // "↓ N new lines": only while scrolled up
    if (L.prefs.jump_button && s.scroll.scrollable_y() && !s.scroll.at_bottom()) {
        const bool hov = u.hov(id, 1);
        const std::string what = s.new_lines > 0
            ? "\u2193 " + std::to_string(s.new_lines) + (s.new_lines == 1 ? " new line" : " new lines")
            : std::string{"\u2193 Jump to latest"};
        Node pill = (h(text_owned(what) | font(L.text_size) | monospace | fg(hov ? L.pal.mark_fg() : L.pal.fg()))
                     | pad(2, 6) | bg(hov ? L.pal.mark_bg() : L.pal.bg()) | border(1, L.pal.fg().fade(0.5f))).build();
        pill.style().id = node_id(id, 1);
        pill.style().cursor = CursorShape::pointer;
        layers.push_back((v(spacer(), h(spacer(), node(std::move(pill)))) | pad(4) | size(pct(100), pct(100)) | absolute(0, 0)).build());
    }
    Node area = (z(std::move(layers)) | grow(1, 1) | min_size(0, 0) | fill_height()).build();
    if (L.overlay_scrollbars) return frame(u, (node(std::move(area)) | fill_both() | bg(L.pal.bg())).build());
    return frame(u, (h(node(std::move(area)), node(vscrollbar(u, s.scroll, L.ui.fg, L.ui.bg, std::string{id} + "-sb")))
                     | fill_both() | bg(L.pal.bg())).build());
}

}  // namespace ircpp::ui
