#pragma once
// ircpp/cmdpopup.hpp — the "/" command list over the input box
//
//   the list            @theme_base_color, 1px alpha(currentColor, .3), square
//   rows                  padding 2px 6px: the name in bold, what to type
//                         after it (max 30 chars), what it does (dim, ...)
//   selected row          accent fill, accent-fg text
//   group headings      headings: bold, smaller, opacity .7, 3px 6px 1px
//   usage line          the usage line, the current argument underlined
//   details             the selected command explained, 3 lines, top rule .2
//   key line            "Up/Down pick · Tab or Enter fill in · Esc closes"
//   9 rows show; more scroll (the list is 9.5 rows tall)

#include "controls.hpp"

#include <string>
#include <vector>

namespace ircpp::ui {

struct CmdItem {
    std::string name, middle, desc;
    std::string heading;   ///< a group heading above this row
};

struct CmdPopupState {
    std::vector<CmdItem> items;
    int selected = 0;
    std::string hint;          ///< the usage line ("JOIN <channel> [key]"); empty: none
    std::string hint_arg;      ///< which part of it is underlined
    std::string details;       ///< the selected command explained
    bool show_keys = true;
};

/// Rows: id_of(id, i).
[[nodiscard]] inline Node cmd_popup(const Ui& u, std::string_view id, const CmdPopupState& s, float width_px) {
    const Chrome& k = u.L.ui;
    const float fs = u.L.ui_size;
    const float small = std::round(fs * 0.833f);
    std::vector<Node> col;
    if (!s.hint.empty()) {
        std::vector<Node> parts;
        const auto at = s.hint_arg.empty() ? std::string::npos : s.hint.find(s.hint_arg);
        if (at == std::string::npos) parts.push_back(Node(text_owned(s.hint) | font(fs) | fg(k.fg)));
        else {
            parts.push_back(Node(text_owned(s.hint.substr(0, at)) | font(fs) | fg(k.fg)));
            parts.push_back(Node(text_owned(s.hint_arg) | font(fs) | bold | underline | fg(k.fg)));
            parts.push_back(Node(text_owned(s.hint.substr(at + s.hint_arg.size())) | font(fs) | fg(k.fg)));
        }
        col.push_back((h_list(std::move(parts)) | pad(2, 6) | fill_width()).build());
    }
    // column widths: the size groups of the GTK list
    float name_w = 0, mid_w = 0;
    for (const CmdItem& it : s.items) {
        name_w = std::max(name_w, u.advance(it.name, fs, false) * 1.06f);
        mid_w = std::max(mid_w, std::min(u.advance(it.middle, fs, false), fs * 0.55f * 30));
    }
    const std::size_t shown = std::min<std::size_t>(s.items.size(), 9);
    const float row_h = std::round(fs * 1.25f) + 4;
    std::vector<Node> rows;
    for (std::size_t i = 0; i < shown; ++i) {
        const CmdItem& it = s.items[i];
        if (!it.heading.empty())
            rows.push_back((h(text_owned(it.heading) | font(small) | bold | fg(k.fg.fade(0.7f))) | pad(3, 6, 1, 6)).build());
        const bool sel = static_cast<int>(i) == s.selected;
        const bool hov = u.hov(id, i);
        const Rgb ink = sel ? k.selected_fg : k.fg;
        Node r = (h(text_owned(it.name) | font(fs) | bold | fg(ink) | width(name_w),
                    text_owned(it.middle) | font(fs) | fg(ink) | width(mid_w),
                    text_owned(it.desc) | font(fs) | fg(sel ? ink.fade(0.85f) : k.dim) | grow())
                  | gap(12) | align(Align::center) | pad(2, 6) | height(row_h) | fill_width()
                  | bg(sel ? k.selected_bg : hov ? k.fg.fade(0.06f) : k.base.fade(0.0f))).build();
        r.style().id = node_id(id, i);
        rows.push_back(std::move(r));
    }
    col.push_back((v_list(std::move(rows)) | fill_width()).build());
    if (!s.details.empty())
        col.push_back((v(box() | height(1) | fill_width() | bg(k.fg.fade(0.2f)),
                         text_owned(s.details) | font(fs) | fg(k.fg) | wrap_text | clamp_lines(3) | pad(3, 6))
                       | fill_width()).build());
    if (s.show_keys)
        col.push_back((v(box() | height(1) | fill_width() | bg(k.fg.fade(0.12f)),
                         text_owned("\u2191\u2193 pick \u00b7 Tab or Enter fill in \u00b7 Enter on a whole name sends it \u00b7 Esc closes")
                             | font(small) | fg(k.dim) | pad(1, 6, 2, 6))
                       | fill_width()).build());
    return (v_list(std::move(col)) | width(width_px) | bg(k.base) | border(1, k.fg.fade(0.3f))).build();
}

}  // namespace ircpp::ui
