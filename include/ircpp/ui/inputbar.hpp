#pragma once
// ircpp/inputbar.hpp — the strips around the chat box
//
//   topic bar   an entry in the input-box style (the text font and
//               colours, square), then the mode buttons <tt>c n t i m b</tt>
//               (flat toggles) with the key (115px) and limit (30px) entries
//   input row   the nick button (flat, padding 1px 4px; the op icon before the
//               nick with gui_input_icon; COL_AWAY when away) and the input box
//   typing      "alice is typing..." under it, dim, left-aligned
//   search bar  [x] Find: [entry 180] [<] [>] [ ] Highlight all [ ] Match case [ ] Regex
//   reply bar   "replying to alice: ...": 3px accent edge on the left, a
//               6% fg tint, padding 2px 4px 2px 8px

#include "controls.hpp"

#include <string>
#include <vector>

namespace ircpp::ui {

struct ModeState {
    bool c = false, n = true, t = true, i = false, m = false;
    std::string key, limit;
};

/// The topic bar. Topic entry: id_of(id); mode buttons: id_of(id_modes, 0..5);
/// the key/limit entries id_of(id_modes, 6/7).
[[nodiscard]] inline Node topic_bar(const Ui& u, std::string_view id, std::string_view id_modes,
                                    std::string_view topic, bool show_modes, const ModeState& ms = {},
                                    bool editable = true) {
    std::vector<Node> row;
    row.push_back(entry(u, id, topic, {.sensitive = true, .input_style = true}));
    if (show_modes) {
        const char* letters[] = {"c", "n", "t", "i", "m", "b"};
        const bool on[] = {ms.c, ms.n, ms.t, ms.i, ms.m, false};
        std::vector<Node> btns;
        for (std::size_t i = 0; i < 6; ++i)
            btns.push_back(button(u, id_modes, {}, {.flat = true, .checked = on[i], .pad_x = 4, .pad_y = 1, .min_height = 17,
                                                     .icon = mono(u, letters[i], u.L.ui.fg).build()}, i));
        btns.push_back(button(u, id_modes, {}, {.flat = true, .pad_x = 4, .pad_y = 1, .min_height = 17,
                                                 .icon = mono(u, "k", u.L.ui.fg).build()}, 8));
        btns.push_back(entry(u, id_modes, ms.key, {.width = 115}, 6));
        btns.push_back(button(u, id_modes, {}, {.flat = true, .pad_x = 4, .pad_y = 1, .min_height = 17,
                                                 .icon = mono(u, "l", u.L.ui.fg).build()}, 9));
        btns.push_back(entry(u, id_modes, ms.limit, {.width = 30}, 7));
        row.push_back((h_list(std::move(btns), 1) | align(Align::center)).build());
    }
    (void)editable;
    return (h_list(std::move(row), 3) | align(Align::center) | fill_width()).build();
}

struct InputState {
    std::string nick = "ircpp";
    Prefix prefix = Prefix::none;    ///< your mode in this channel
    bool away = false;
    std::string text;
    bool focused = true;
    int caret = -1;                  ///< bytes; -1: the end
    int sel_anchor = -1;             ///< selection from here to the caret (-1: none)
    std::vector<std::pair<int, int>> misspelled;   ///< spell checking: byte ranges
    std::string typing;              ///< "alice is typing..."; empty: hidden

    [[nodiscard]] int caret_at() const noexcept {
        return caret < 0 ? static_cast<int>(text.size()) : std::min(caret, static_cast<int>(text.size()));
    }
    [[nodiscard]] bool has_selection() const noexcept { return sel_anchor >= 0 && sel_anchor != caret_at(); }
};

/// The input row and the typing line. Nick button: id_of(id_nick); input: id_of(id).
[[nodiscard]] inline Node input_row(const Ui& u, std::string_view id, std::string_view id_nick, const InputState& s) {
    const Look& L = u.L;
    std::vector<Node> row;
    if (L.prefs.input_nick) {
        // the mode icon sits before the button (gui_input_icon), the nick in it
        if (L.prefs.input_icon && s.prefix != Prefix::none) row.push_back(ulist_icon(s.prefix));
        Node face = button_face(u, Node(label_c(u, s.nick, s.away ? L.pal[COL_AWAY] : L.ui.fg)), u.hov(id_nick), u.prs(id_nick),
                                {.pad_x = 4, .pad_y = 1, .min_height = 20});
        face.style().id = node_id(id_nick);
        row.push_back(std::move(face));
    }
    row.push_back(entry(u, id, s.text, {.focused = s.focused, .input_style = true, .caret = s.caret,
                                        .sel_from = s.has_selection() ? s.sel_anchor : -1, .sel_to = s.caret_at(),
                                        .misspelled = s.misspelled}));
    std::vector<Node> col;
    col.push_back((h_list(std::move(row), 3) | align(Align::center) | fill_width()).build());
    if (!s.typing.empty())
        col.push_back((node(Node(dim_label(u, s.typing) | font(L.ui_size * 0.92f))) | pad(0, 2)).build());
    return (v_list(std::move(col), 1) | fill_width()).build();
}

struct SearchState {
    std::string query;
    bool highlight_all = false, match_case = false, regex = false;
    bool not_found = false;
    bool focused = true;
};

/// The find bar. Parts of id_of(id, i): 0 close, 1 entry, 2 back, 3 forward,
/// 4 highlight all, 5 match case, 6 regex.
[[nodiscard]] inline Node search_bar(const Ui& u, std::string_view id, const SearchState& s) {
    const Chrome& k = u.L.ui;
    const auto flat_icon = [&](Node icon, std::size_t i) {
        return button(u, id, {}, {.flat = true, .pad_x = 3, .pad_y = 1, .min_height = 17, .icon = std::move(icon)}, i);
    };
    return (h(node(flat_icon(close_icon(k.fg, 16), 0)),
              label(u, "Find:"),
              node(entry(u, id, s.query, {.focused = s.focused, .error = s.not_found, .width = 180}, 1)),
              node(flat_icon(arrow_icon('l', k.fg, 16), 2)),
              node(flat_icon(arrow_icon('r', k.fg, 16), 3)),
              node(check(u, id, s.highlight_all, "_Highlight all", true, 4)),
              node(check(u, id, s.match_case, "Mat_ch case", true, 5)),
              node(check(u, id, s.regex, "_Regex", true, 6)))
            | gap(5) | align(Align::center) | fill_width()).build();
}

/// The reply bar over the input box ("replying to alice: ..." and a close).
[[nodiscard]] inline Node reply_bar(const Ui& u, std::string_view id, std::string_view nick, std::string_view quote) {
    const Chrome& k = u.L.ui;
    Node close = button(u, id, {}, {.flat = true, .pad_x = 4, .pad_y = 0, .min_height = 14, .icon = close_icon(k.fg, 14)});
    return (h(box() | width(3) | bg(k.selected_bg),
              h(text_owned("replying to ") | font(u.L.ui_size) | fg(k.fg),
                text_owned(std::string{nick}) | font(u.L.ui_size) | bold | fg(k.fg),
                text_owned(": " + std::string{quote}) | font(u.L.ui_size) | fg(k.fg.fade(0.7f)) | grow())
                  | align(Align::center) | pad(2, 4, 2, 8) | grow(),
              node(std::move(close)))
            | align(Align::stretch) | bg(k.fg.fade(0.06f)) | margin(2, 0) | fill_width()).build();
}

}  // namespace ircpp::ui
