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
    if (u.L.modern()) {
        // a header over the chat: the topic, one line, in the chat's colours
        const Look& L = u.L;
        Node t = topic.empty() ? Node(text<"No topic"> | font(L.ui_size) | italic | fg(L.pal.fg().fade(0.45f)))
                               : Node(text_owned(strip_irc(topic)) | font(L.ui_size) | fg(L.pal.fg().fade(0.8f)) | ellipsis
                                      | grow(1, 1) | min_size(0, 0));
        Node bar = (h(node(std::move(t))) | align(Align::center) | pad(0, 14) | height(std::round(L.ui_size * 1.25f) + L.dense(18, 12))
                    | fill_width() | bg(L.pal.bg()) | inner_shadow(0, paint::hair(L, 0.08f), {0, -1})).build();
        bar.style().id = node_id(id);
        (void)id_modes; (void)show_modes; (void)ms; (void)editable;
        return bar;
    }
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
    bool caret_on = true;            ///< the caret's blink phase (the program toggles it)

    // written by input_row() as it lays the text out (derived, like
    // ChatState::tops), so a press can be mapped to a caret position
    mutable std::vector<float> xs{};  ///< the caret's x at each byte, from the text's left edge
    mutable float shift = 0;          ///< how far the text is scrolled left to keep the caret in view
    mutable float text_left = 6;      ///< the entry's border and padding (written by input_row: the engine decides)

    [[nodiscard]] int caret_at() const noexcept {
        return caret < 0 ? static_cast<int>(text.size()) : std::min(caret, static_cast<int>(text.size()));
    }
    [[nodiscard]] bool has_selection() const noexcept { return sel_anchor >= 0 && sel_anchor != caret_at(); }
};

/// The input row. The input box is id_of(id), the nick button id_of(id_nick).
/// `width`: the row's width, so a long line scrolls to keep the caret in view
/// (0: unknown, the text is clipped).
[[nodiscard]] inline Node input_row(const Ui& u, std::string_view id, std::string_view id_nick, const InputState& s,
                                    float width = 0) {
    const Look& L = u.L;
    std::vector<Node> row;
    float used = 0;   // what the nick button and icon take
    const bool flush = L.modern() && L.prefs.input_flush;
    if (L.prefs.input_nick) {
        // the mode icon sits before the button (gui_input_icon), the nick in it
        if (L.prefs.input_icon && s.prefix != Prefix::none && !L.modern()) { row.push_back(ulist_icon(s.prefix)); used += 19; }
        const Rgb face_bg = u.hov(id_nick) ? mix(L.pal.bg(), L.pal.fg(), 0.1f) : mix(L.pal.bg(), L.pal.fg(), 0.055f);
        Node face = flush
            ? (h(label_c(u, s.nick, s.away ? L.pal[COL_AWAY] : L.pal.fg().fade(0.85f)) | bold) | center | pad(0, 14) | bg(face_bg)).build()
            : L.modern()
            ? (h(label_c(u, s.nick, s.away ? L.pal[COL_AWAY] : L.pal.fg().fade(0.85f)) | bold)
               | center | pad(0, 12) | height(L.skin->control_h + 6) | radius(L.r(L.skin->radius + 2)) | bg(face_bg)).build()
            : button_face(u, Node(label_c(u, s.nick, s.away ? L.pal[COL_AWAY] : L.ui.fg)), u.hov(id_nick), u.prs(id_nick),
                          {.pad_x = 4, .pad_y = 1, .min_height = 20});
        face.style().id = node_id(id_nick);
        face.style().cursor = CursorShape::arrow;
        row.push_back(std::move(face));
        if (flush) row.push_back((box() | min_size(1, 0) | bg(L.pal.fg().fade(0.1f))).build());   // `width` is the parameter here
        used += std::ceil(u.advance(s.nick, L.ui_size, false)) + (flush ? 28.0f + 1.0f : L.modern() ? 24.0f + 8.0f : 8.0f + 3.0f);
    }
    // where every byte boundary lands, then a scroll that keeps the caret in view
    const bool mono_font = L.prefs.input_style;
    const float fs = mono_font ? L.text_size : L.ui_size;
    const std::size_t n = s.text.size();
    s.xs.assign(n + 1, 0.0f);
    if (mono_font) {
        const float cell = u.cell();
        int cols = 0;
        for (std::size_t b = 1; b <= n; ++b) {
            if ((static_cast<unsigned char>(s.text[b - 1]) & 0xC0) != 0x80) ++cols;
            s.xs[b] = static_cast<float>(cols) * cell;
        }
    } else {
        for (std::size_t b = 1; b <= n; ++b)
            s.xs[b] = b == n || (static_cast<unsigned char>(s.text[b]) & 0xC0) != 0x80
                    ? u.advance(std::string_view{s.text}.substr(0, b), fs, false) : s.xs[b - 1];
    }
    s.text_left = L.modern() ? 11.0f : 6.0f;
    if (width > 0) {
        const float inner = std::max(width - used - 2 * s.text_left, 20.0f);
        const float caret_x = s.xs[static_cast<std::size_t>(s.caret_at())], total = s.xs.back();
        float shift = s.shift;
        if (caret_x - shift > inner - 2) shift = caret_x - inner + 2;
        if (caret_x - shift < 0) shift = std::max(caret_x - inner / 3, 0.0f);   // jump back by a third, as GTK does
        if (total - shift < inner - 2) shift = std::max(total - inner + 2, 0.0f);
        s.shift = shift;
    } else {
        s.shift = 0;
    }
    row.push_back(entry(u, id, s.text, {.focused = s.focused, .input_style = true, .bare = flush, .caret = s.caret,
                                        .sel_from = s.has_selection() ? s.sel_anchor : -1, .sel_to = s.caret_at(),
                                        .shift = s.shift, .caret_on = s.caret_on, .caret_shape = L.prefs.caret_shape,
                                        .misspelled = s.misspelled}));
    std::vector<Node> col;
    col.push_back((h_list(std::move(row), flush ? 0.0f : L.modern() ? 8.0f : 3.0f) | align(flush ? Align::stretch : Align::center) | fill_width()).build());
    if (!s.typing.empty())
        col.push_back((node(Node(dim_label(u, s.typing) | font(L.ui_size * 0.92f))) | pad(2, flush ? 10.0f : 2.0f)).build());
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
