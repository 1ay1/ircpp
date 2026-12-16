#pragma once
// ircpp/listview.hpp — the multi-column list
//
//   header      buttons padding 4px 6px 5px 6px, bold, square, no fill; a
//               1px alpha(currentColor, .18) line under the header and right
//               of each title; the sort arrow at the right of the sorted one
//               (ascending is drawn pointing DOWN, as GTK2 did)
//   rows        cell padding 4px 4px 3px 4px (2/1 compact); no stripes, no
//               row lines; hover alpha(fg, .06); selected: the accent, even
//               when the list doesn't have focus
//   frame       the list sits in a framed GtkScrolledWindow
//   toggles     a centred 14px check box in its cell

#include "controls.hpp"

#include <string>
#include <vector>

namespace ircpp {

struct Column {
    std::string title;
    float width = 0;          ///< fixed width (0: natural / expand)
    bool expand = false;
    bool right = false;       ///< xalign 1 (numbers)
    bool toggle = false;      ///< cells are "0"/"1" drawn as check boxes
};

struct ListState {
    std::vector<std::vector<std::string>> rows;
    std::vector<int> selected;
    std::vector<int> bold;    ///< rows in bold (the Network List's favourites)
    int sort_column = -1;
    bool ascending = true;
    bool headers = true;
    bool compact = false;
};

/// Rows: id_of(id, i); header buttons: id_of(id_head, column).
[[nodiscard]] inline Node list_view(const Ui& u, std::string_view id, std::string_view id_head,
                                    const std::vector<Column>& cols, const ListState& s) {
    const Chrome& k = u.L.ui;
    const float fs = u.L.ui_size;
    const bool compact = s.compact || u.L.prefs.compact;
    const float row_h = std::round(fs * 1.25f) + (compact ? 3 : 7);
    // the column widths: fixed, else the widest cell (capped), expanders grow
    std::vector<float> w(cols.size(), 0.0f);
    for (std::size_t c = 0; c < cols.size(); ++c) {
        if (cols[c].width > 0) { w[c] = cols[c].width; continue; }
        float m = u.advance(cols[c].title, fs, false) + 30;
        for (std::size_t r = 0; r < std::min<std::size_t>(s.rows.size(), 200); ++r)
            if (c < s.rows[r].size()) m = std::max(m, u.advance(s.rows[r][c], fs, false) + 8);
        w[c] = cols[c].toggle ? 40.0f : std::min(m, 360.0f);
    }
    const auto cell = [&](std::size_t c, Node content) {
        auto n = node(std::move(content)) | pad(compact ? 2.0f : 4.0f, 4, compact ? 1.0f : 3.0f, 4) | height(row_h)
               | align(Align::center) | clip;
        Node out = Node(std::move(n));
        if (cols[c].expand) { out.style().layout.grow = 1; out.style().layout.shrink = 1; out.style().layout.min_width = px(w[c]); }
        else out.style().layout.width = px(w[c]);
        if (cols[c].right) out.style().layout.justify = Justify::end;
        if (cols[c].toggle) out.style().layout.justify = Justify::center;
        return out;
    };
    std::vector<Node> lines;
    if (s.headers) {
        std::vector<Node> heads;
        for (std::size_t c = 0; c < cols.size(); ++c) {
            std::vector<Node> t;
            t.push_back(Node(text_owned(cols[c].title) | font(fs) | bold | fg(k.fg) | grow()));
            if (static_cast<int>(c) == s.sort_column) t.push_back(arrow_icon(s.ascending ? 'd' : 'u', k.fg.fade(0.7f), 14));
            auto hb = h_list(std::move(t), 2) | align(Align::center) | pad(4, 6, 5, 6)
                    | bg(u.hov(id_head, c) ? k.fg.fade(0.05f) : k.base.fade(0.0f));
            Node hn = Node(std::move(hb));
            if (cols[c].expand) { hn.style().layout.grow = 1; hn.style().layout.shrink = 1; hn.style().layout.min_width = px(w[c]); }
            else hn.style().layout.width = px(w[c]);
            hn.style().id = node_id(id_head, c);
            heads.push_back(std::move(hn));
            heads.push_back(vline(k.fg.fade(0.18f)));
        }
        lines.push_back((h_list(std::move(heads)) | fill_width()).build());
        lines.push_back(hline(k.fg.fade(0.18f)));
    }
    for (std::size_t r = 0; r < s.rows.size(); ++r) {
        const bool sel = std::find(s.selected.begin(), s.selected.end(), static_cast<int>(r)) != s.selected.end();
        const bool hov = u.hov(id, r);
        const Rgb ink = sel ? k.selected_fg : k.text;
        std::vector<Node> cells;
        for (std::size_t c = 0; c < cols.size(); ++c) {
            const std::string v = c < s.rows[r].size() ? s.rows[r][c] : std::string{};
            if (cols[c].toggle) cells.push_back(cell(c, check_box(u, v == "1", false, true, false)));
            else {
                const bool b = std::find(s.bold.begin(), s.bold.end(), static_cast<int>(r)) != s.bold.end();
                Node t = Node(text_owned(v) | font(fs) | fg(ink));
                if (b) { t.style().text.set |= text_bits::weight; t.style().text.weight = FontWeight::extra_bold; }
                cells.push_back(cell(c, std::move(t)));
            }
            if (s.headers) cells.push_back(gap_box(1, 1));
        }
        Node row = (h_list(std::move(cells)) | fill_width()
                    | bg(sel ? k.selected_bg : hov ? k.fg.fade(0.06f) : k.base.fade(0.0f))).build();
        row.style().id = node_id(id, r);
        lines.push_back(std::move(row));
    }
    return frame(u, (v_list(std::move(lines)) | fill_both() | bg(k.base)).build());
}

}  // namespace ircpp
