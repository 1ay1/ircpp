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
#include <cctype>
#include <cmath>
#include <string>
#include <vector>

namespace ircpp::ui {

/// A reaction under a message: the emoji, how many, whether you're one.
struct ChatReaction {
    std::string emoji;
    int count = 0;
    bool mine = false;
    std::string who;   ///< "alice, bob" (the tooltip)
};

struct ChatLine {
    std::string stamp;        ///< already formatted ("12:31 ")
    std::string text;         ///< "left\tright", with mIRC codes
    bool day = false;         ///< a day separator: `text` is the date
    bool selected = false;
    // IRCv3 (the modern layout shows them)
    std::size_t line = 0;             ///< the client's absolute line number (0: a day row)
    std::string msgid;                ///< its id: what replies and reactions point at
    std::string reply_msgid;          ///< what it answers
    std::string reply_nick, reply_text;   ///< ... shown above it
    std::vector<ChatReaction> reactions;
    bool bot = false;
    bool mine = false;                ///< you sent it
    /// a folded run of joins, parts, nick and mode changes: how many lines
    /// it stands for (0: an ordinary line), and whether they're shown under it
    int fold = 0;
    bool fold_open = false;
    // conversations (IRC has no threads: people answer "alice: ...")
    std::string nick;                 ///< who said it (messages and actions)
    std::string to_nick;              ///< who it opens by addressing ("alice: ..."), if they're here
    std::size_t reply_line = 0;       ///< the line it answers by that address (client line; 0: none)
    bool hilight = false;             ///< it mentions you
};

/// The byte offset of codepoint `cp` in `s` (its size past the end).
[[nodiscard]] inline std::size_t cp_offset(std::string_view s, int cp) noexcept {
    std::size_t i = 0;
    for (int n = 0; i < s.size(); ++i) {
        if ((static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) continue;
        if (n++ == cp) return i;
    }
    return s.size();
}
/// Codepoints [a, b) of `s`.
[[nodiscard]] inline std::string cp_substr(std::string_view s, int a, int b) {
    const std::size_t x = cp_offset(s, std::max(a, 0)), y = cp_offset(s, std::max(b, a));
    return std::string{s.substr(x, y - x)};
}

/// Where each row of a message starts when it is word-wrapped to `cols`
/// columns of the (monospace) chat font, in codepoints of its plain text.
/// A word that doesn't fit moves to the next row; one longer than a row is
/// broken. The paragraph wraps the same way, so this is its exact shape.
[[nodiscard]] inline std::vector<int> wrap_starts(std::string_view plain, int cols) {
    cols = std::max(cols, 1);
    std::vector<int> starts{0};
    int col = 0, cp = 0, row_start = 0;
    std::size_t i = 0;
    while (i < plain.size()) {
        std::size_t j = plain.find(' ', i);
        j = j == std::string_view::npos ? plain.size() : plain.find_first_not_of(' ', j);
        if (j == std::string_view::npos) j = plain.size();
        const std::string_view word = plain.substr(i, j - i);
        const int len = utf8_len(word);
        std::size_t trail = 0;
        while (trail < word.size() && word[word.size() - 1 - trail] == ' ') ++trail;
        const int trimmed = len - static_cast<int>(trail);
        if (col > 0 && col + trimmed > cols) { row_start = cp; starts.push_back(cp); col = 0; }
        col += len;
        cp += len;
        while (col > cols) { row_start += cols; starts.push_back(row_start); col -= cols; }
        i = j;
    }
    return starts;
}

/// A place in the chat: a line, and a codepoint of its message text (-1:
/// the left of the line, where a selection takes whole lines).
struct ChatPos {
    int line = -1, col = -1;
    friend constexpr bool operator==(ChatPos, ChatPos) = default;
};

struct ChatState {
    std::vector<ChatLine> lines;
    int marker_after = -1;    ///< the marker line goes under this line
    int hover_url_line = -1;  ///< the line whose link the pointer is on
    int new_lines = 0;        ///< lines that came in while scrolled up
    ScrollState scroll{};     ///< offset.y huge: stuck to the bottom
    /// a drag selection from the anchor to the end (-1: none). With the
    /// columns at -1 it takes whole lines [min, max]; else it runs from one
    /// character of the message text to another, as in a text view.
    int sel_anchor = -1, sel_end = -1;
    int sel_anchor_col = -1, sel_end_col = -1;
    /// where each line starts, in content px: written by xtext() as it
    /// lays the lines out, so a press can be mapped to a line
    mutable std::vector<float> tops{};
    /// the links on screen, in the order xtext() drew them: (line, url).
    /// Link k is the node id_of(id + "-url", k).
    mutable std::vector<std::pair<int, std::string>> urls{};
    /// the reaction chips on screen, in the order drawn: (view line, emoji).
    /// Chip k is id_of(id + "-react", k); a reply's quote id_of(id + "-reply", view line).
    mutable std::vector<std::pair<int, std::string>> reacts{};
    /// shown under the chat: who is typing ("" none)
    std::string typing;
    bool loading_older = false;   ///< asked the server for older messages
    /// following a conversation: this person's messages, the ones to them and
    /// their partners' answers stand out, the rest dims (or hides) ("": off)
    std::string follow;
    bool follow_hides = false;    ///< hide the rest instead of dimming it
    /// the message column, as xtext() last laid it out: where it starts,
    /// how wide it is, one cell and one row of the font
    mutable float text_x = 0, text_w = 0, cell_w = 8, line_h = 16;
    /// where each line's message text starts below its top (the modern
    /// layout puts a name header above the first message of a group)
    mutable std::vector<float> body_dy{};

    [[nodiscard]] bool char_mode() const noexcept { return sel_anchor_col >= 0; }
    [[nodiscard]] bool has_selection() const noexcept {
        if (sel_anchor < 0 || sel_end < 0) return false;
        return !char_mode() || sel_anchor != sel_end || sel_anchor_col != sel_end_col;
    }
    /// the selection's ends, first one first
    [[nodiscard]] std::pair<ChatPos, ChatPos> ordered() const noexcept {
        ChatPos a{sel_anchor, sel_anchor_col}, b{sel_end, sel_end_col};
        if (b.line < a.line || (b.line == a.line && b.col < a.col)) std::swap(a, b);
        return {a, b};
    }
    [[nodiscard]] bool in_selection(int i) const noexcept {
        if (sel_anchor < 0 || sel_end < 0) return false;
        return i >= std::min(sel_anchor, sel_end) && i <= std::max(sel_anchor, sel_end);
    }
    /// The selected codepoints of line i's message text, in a character
    /// selection ({-1, -1}: none of it).
    [[nodiscard]] std::pair<int, int> selected_cols(int i) const noexcept {
        if (!char_mode() || !has_selection() || !in_selection(i)) return {-1, -1};
        const auto [a, b] = ordered();
        constexpr int all = 1 << 30;
        return {i == a.line ? a.col : 0, i == b.line ? b.col : all};
    }
    /// the line at content y (from tops)
    [[nodiscard]] int line_at(float y) const noexcept {
        if (tops.empty()) return -1;
        const auto it = std::upper_bound(tops.begin(), tops.end(), y);
        const int i = static_cast<int>(it - tops.begin()) - 1;
        return std::clamp(i, 0, static_cast<int>(lines.size()) - 1);
    }
    /// The place under (x, content y), from the last layout.
    [[nodiscard]] ChatPos pos_at(float x, float y) const {
        const int line = line_at(y);
        if (line < 0 || lines[static_cast<std::size_t>(line)].day) return {line, -1};
        if (x < text_x) return {line, -1};
        const std::string plain = strip_irc(split_tab(lines[static_cast<std::size_t>(line)].text).right);
        const std::vector<int> starts = wrap_starts(plain, static_cast<int>(text_w / std::max(cell_w, 1.0f)));
        const float dy = static_cast<std::size_t>(line) < body_dy.size() ? body_dy[static_cast<std::size_t>(line)] : 0.0f;
        const int r = std::clamp(static_cast<int>((y - tops[static_cast<std::size_t>(line)] - dy) / std::max(line_h, 1.0f)), 0,
                                 static_cast<int>(starts.size()) - 1);
        const int row_end = r + 1 < static_cast<int>(starts.size()) ? starts[static_cast<std::size_t>(r) + 1] : utf8_len(plain);
        const int k = static_cast<int>(std::round((x - text_x) / std::max(cell_w, 1.0f)));
        return {line, starts[static_cast<std::size_t>(r)] + std::clamp(k, 0, row_end - starts[static_cast<std::size_t>(r)])};
    }
    /// The word (or link) at a place: its codepoints [first, second).
    [[nodiscard]] std::pair<int, int> word_at(ChatPos p) const {
        if (p.line < 0 || p.col < 0) return {-1, -1};
        const std::string plain = strip_irc(split_tab(lines[static_cast<std::size_t>(p.line)].text).right);
        std::vector<std::size_t> at;   // byte offset of each codepoint
        for (std::size_t i = 0; i < plain.size(); ++i)
            if ((static_cast<unsigned char>(plain[i]) & 0xC0) != 0x80) at.push_back(i);
        const int n = static_cast<int>(at.size());
        const auto space = [&](int c) { return c < 0 || c >= n || plain[at[static_cast<std::size_t>(c)]] == ' '; };
        int a = std::min(p.col, n), b = a;
        if (space(a) && !space(a - 1)) a = b = a - 1;
        if (space(a)) return {p.col, p.col};
        while (!space(a - 1)) --a;
        while (!space(b)) ++b;
        return {a, b};
    }
};

/// The selected text, as it would be pasted: a character selection copies
/// what's highlighted (later lines with their nick), a line selection whole
/// lines with their stamps.
[[nodiscard]] inline std::string selected_chat_text(const ChatState& ch) {
    if (!ch.has_selection()) return {};
    std::string out;
    const int a = std::min(ch.sel_anchor, ch.sel_end), b = std::max(ch.sel_anchor, ch.sel_end);
    for (int i = a; i <= b && i < static_cast<int>(ch.lines.size()); ++i) {
        const ChatLine& l = ch.lines[static_cast<std::size_t>(i)];
        const Split sp = split_tab(l.text);
        const std::string left = strip_irc(sp.left), right = strip_irc(sp.right);
        if (!ch.char_mode()) {
            out += l.stamp + left + (left.empty() ? "" : " ") + right + "\n";
            continue;
        }
        const auto [c0, c1] = ch.selected_cols(i);
        if (i > a) out += "\n" + (left.empty() ? std::string{} : left + " ");
        out += cp_substr(right, c0, c1);
    }
    return out;
}

/// Selecting in the chat with the pointer, as a text view does: a press on
/// the message text starts a character selection (a double press takes the
/// word, a triple the line), a press left of it -- on the stamp or nick --
/// takes whole lines. `x`, `y`: in the chat's content (scrolled) space.
namespace chat_select {
inline void press(ChatState& ch, float x, float y, int count) {
    const ChatPos p = ch.pos_at(x, y);
    ch.sel_anchor = p.line;
    ch.sel_end = -1;
    ch.sel_anchor_col = ch.sel_end_col = -1;
    if (p.line < 0) return;
    if (count >= 3 || (count == 2 && p.col < 0)) { ch.sel_end = p.line; return; }
    if (count == 2) {
        const auto [a, b] = ch.word_at(p);
        ch.sel_end = p.line;
        ch.sel_anchor_col = a;
        ch.sel_end_col = b;
        return;
    }
    ch.sel_anchor_col = p.col;   // -1 on the left: whole lines
}
inline void drag(ChatState& ch, float x, float y) {
    if (ch.sel_anchor < 0) return;
    const ChatPos p = ch.pos_at(x, y);
    ch.sel_end = p.line;
    if (ch.char_mode()) ch.sel_end_col = p.col < 0 ? 0 : p.col;
}
inline void clear(ChatState& ch) {
    ch.sel_anchor = ch.sel_end = -1;
    ch.sel_anchor_col = ch.sel_end_col = -1;
}
}  // namespace chat_select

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
/// A link as written in text, less the punctuation that ends a sentence.
[[nodiscard]] inline std::string url_of(std::string_view w) {
    while (!w.empty() && (w.back() == ' ' || w.back() == '.' || w.back() == ',' || w.back() == '!' || w.back() == '?'
                          || w.back() == ':' || w.back() == ';' || w.back() == '\'' || w.back() == '"'
                          || (w.back() == ')' && w.find('(') == std::string_view::npos)))
        w.remove_suffix(1);
    return std::string{w};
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

/// Where a paragraph's links go: their node ids are id_of(id, k) for k
/// counting up from out->size(), and each is recorded with its line.
struct LinkSink {
    std::string_view id;
    int line = -1;
    std::vector<std::pair<int, std::string>>* out = nullptr;
};

/// The right-hand text of one line: one node when it is a single style
/// (most lines), else a node per word so styles can change mid-line and the
/// line still wraps word by word. With `links`, every link is a node of its
/// own that underlines under the pointer. `sel`: codepoints [first, second)
/// drawn selected (a character selection).
[[nodiscard]] inline Node chat_paragraph(const Ui& u, std::string_view s, bool selected, bool link_hover,
                                         LinkSink links = {}, std::pair<int, int> sel = {-1, -1}) {
    const Look& L = u.L;
    const Rgb dflt = selected ? L.pal.mark_fg() : L.pal.fg();
    const std::vector<Run> runs = parse_irc(s);
    std::vector<Node> words;
    bool last_plain = false;   // the last node is one text node (spaces can join it)
    int cp = 0;                // codepoints of plain text so far
    const bool has_sel = sel.first >= 0 && sel.second > sel.first;
    for (const Run& r : runs) {
        Rgb ink = detail::run_fg(L, r, dflt);
        std::optional<Rgb> back;
        if (r.has_bg_rgb) back = hex(r.bg_rgb);
        else if (r.bg >= 0) back = L.pal[r.bg];
        if (r.reverse) { const Rgb f = ink; ink = back.value_or(L.pal.bg()); back = f; }
        if (selected) { ink = L.pal.mark_fg(); back.reset(); }
        // a piece of a word, selected or not
        const auto piece = [&](std::string t, bool sel_piece, bool underline) {
            return sel_piece ? detail::chat_text(u, std::move(t), L.pal.mark_fg(), std::nullopt, r, underline)
                             : detail::chat_text(u, std::move(t), ink, back, r, underline);
        };
        // split into words, each keeping its trailing spaces; spaces that
        // open a run go onto the previous word, so a wrapped line never
        // starts with a blank
        std::size_t i = 0;
        if (!words.empty() && last_plain && !has_sel && !r.text.empty() && r.text[0] == ' ' && !back
            && !words.back().style().text.underline && !words.back().style().text.strikethrough
            && !words.back().style().fill.visible()) {
            const std::size_t lead = r.text.find_first_not_of(' ');
            const std::size_t n = lead == std::string::npos ? r.text.size() : lead;
            words.back().set_text(std::string{words.back().text()} + std::string(n, ' '));
            i = n;
            cp += static_cast<int>(n);
        }
        while (i < r.text.size()) {
            std::size_t j = r.text.find(' ', i);
            j = j == std::string::npos ? r.text.size() : r.text.find_first_not_of(' ', j);
            if (j == std::string::npos) j = r.text.size();
            std::string w = r.text.substr(i, j - i);
            const int len = utf8_len(w);
            const bool is_link = detail::is_url(w);
            const bool hot = is_link && links.out != nullptr && u.hov(links.id, links.out->size());
            const bool underline = hot || (link_hover && is_link);
            // the selection cuts the word into up to three pieces, kept
            // together so the word still wraps as one
            const int a = has_sel ? std::clamp(sel.first - cp, 0, len) : 0;
            const int b = has_sel ? std::clamp(sel.second - cp, 0, len) : 0;
            Node n;
            if (a >= b) n = piece(w, false, underline);
            else if (a == 0 && b == len) n = piece(w, true, underline);
            else {
                std::vector<Node> parts;
                if (a > 0) parts.push_back(piece(cp_substr(w, 0, a), false, underline));
                parts.push_back(piece(cp_substr(w, a, b), true, underline));
                if (b < len) parts.push_back(piece(cp_substr(w, b, len), false, underline));
                n = h_list(std::move(parts)).build();
            }
            last_plain = a >= b || (a == 0 && b == len);
            if (is_link && links.out != nullptr) {
                const std::size_t k = links.out->size();
                links.out->emplace_back(links.line, detail::url_of(w));
                n.style().id = node_id(links.id, k);
                n.style().cursor = CursorShape::pointer;
            }
            words.push_back(std::move(n));
            cp += len;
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
    return static_cast<int>(wrap_starts(strip_irc(right), static_cast<int>(width / cell)).size());
}

/// What a chat line is, for the modern layout.
struct LineShape {
    enum Kind { message, action, event, day } kind = event;
    std::string nick;          ///< message: who said it (no mode prefix)
    char prefix = 0;           ///< '@', '+' ... or 0
};

[[nodiscard]] inline LineShape line_shape(const ChatLine& l) {
    if (l.day) return {LineShape::day, {}, 0};
    if (l.fold > 0) return {LineShape::event, {}, 0};
    std::string left = strip_irc(split_tab(l.text).left);
    while (!left.empty() && left.front() == ' ') left.erase(left.begin());
    while (!left.empty() && left.back() == ' ') left.pop_back();
    if (left == "*") return {LineShape::action, {}, 0};
    char prefix = 0;
    if (!left.empty() && std::string_view{"~&@%+"}.find(left.front()) != std::string_view::npos && left.size() > 1) {
        prefix = left.front();
        left.erase(left.begin());
    }
    const auto nick_char = [](unsigned char c) {
        return std::isalnum(c) != 0 || c >= 0x80 || std::string_view{"[]\\`_^{|}-"}.find(static_cast<char>(c)) != std::string_view::npos;
    };
    const bool is_nick = !left.empty() && left.front() != '-' && std::ranges::all_of(left, nick_char);
    if (!is_nick) return {LineShape::event, {}, 0};
    return {LineShape::message, std::move(left), prefix};
}

namespace detail {
/// The colour a line's left part is drawn in (the nick's), else `dflt`.
[[nodiscard]] inline Rgb left_ink(const Look& L, std::string_view left, std::string_view nick, Rgb dflt) {
    for (const Run& r : parse_irc(left)) {
        if (r.text.find(nick) == std::string::npos) continue;   // a mode prefix in its own colour
        if (r.has_fg_rgb) return hex(r.fg_rgb);
        if (r.fg >= 0) return L.pal[r.fg];
        break;
    }
    return dflt;
}
/// The capital a nick's avatar shows.
[[nodiscard]] inline std::string initial_of(std::string_view nick) {
    for (std::size_t i = 0; i < nick.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(nick[i]);
        if (std::isalnum(c) != 0) return std::string(1, static_cast<char>(std::toupper(c)));
        if (c >= 0x80) {
            std::size_t n = 1;
            while (i + n < nick.size() && (static_cast<unsigned char>(nick[i + n]) & 0xC0) == 0x80) ++n;
            return std::string{nick.substr(i, n)};
        }
    }
    return "?";
}
}  // namespace detail

/// Nicks compared as IRC does, near enough for the view (ASCII case and
/// the rfc1459 brackets).
[[nodiscard]] inline bool same_nick(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    const auto fold = [](char c) {
        if (c >= 'A' && c <= ']') return static_cast<char>(c + 32);   // A-Z [ \ ]
        if (c == '^') return '~';
        return c;
    };
    for (std::size_t i = 0; i < a.size(); ++i) if (fold(a[i]) != fold(b[i])) return false;
    return true;
}

/// Which lines belong to the conversation followed (ChatState::follow): what
/// that person says, what's said to them, and what the people they talk to
/// say to the room or to each other. Day rows stay; everything else is out.
/// All in when nothing is followed.
[[nodiscard]] inline std::vector<char> conversation(const ChatState& s) {
    std::vector<char> in(s.lines.size(), 1);
    if (s.follow.empty()) return in;
    const std::string_view f = s.follow;
    std::vector<std::string_view> partners;
    const auto partner = [&](std::string_view n) {
        return !n.empty() && std::ranges::any_of(partners, [&](std::string_view p) { return same_nick(p, n); });
    };
    for (const ChatLine& l : s.lines) {
        if (same_nick(l.nick, f) && !l.to_nick.empty() && !partner(l.to_nick)) partners.push_back(l.to_nick);
        if (same_nick(l.to_nick, f) && !l.nick.empty() && !partner(l.nick)) partners.push_back(l.nick);
    }
    for (std::size_t i = 0; i < s.lines.size(); ++i) {
        const ChatLine& l = s.lines[i];
        if (l.day) continue;
        in[i] = !l.nick.empty() && (same_nick(l.nick, f) || same_nick(l.to_nick, f)
                                    || (partner(l.nick) && (l.to_nick.empty() || partner(l.to_nick))));
    }
    return in;
}

/// The modern chat, a stream: each sender's messages hang off a thin rail in
/// their colour, their nick (any role or bot badge, then the time) on top; a
/// pause of over five minutes starts a new group. Joins, parts and the like
/// are quiet lines with a mark on the rail and their time after them; a
/// folded run of them (ChatLine::fold) a chevron that opens it; days a
/// centred label. No avatars: the colour and the name say who. Same ids,
/// selection and links as the classic layout.
[[nodiscard]] inline Node modern_chat(const Ui& u, std::string_view id, const ChatState& s, float area_width) {
    const Look& L = u.L;
    const float space = u.cell();
    const float lh = u.chat_line();
    const float gap_top = L.dense(10, 7);   // above a group
    const float lead = 10, rail_w = 12, col_gap = 6;
    const float text_x = lead + rail_w + col_gap;
    const float head_h = std::round(L.ui_size * 1.25f) + L.dense(4, 2);
    const float area_w = (area_width > 0 ? area_width : u.c.size.x * 0.6f) - L.scrollbar_w() - 4;
    const float right_w = std::max(area_w - text_x - 14, 40.0f);
    s.text_x = text_x;
    s.text_w = right_w;
    s.cell_w = space;
    s.line_h = lh;

    const std::size_t count = s.lines.size();
    const bool marker_shown = L.prefs.show_marker && s.marker_after >= 0;
    std::vector<LineShape> shapes(count);
    std::vector<bool> starts_group(count, false);
    std::vector<float> heights(count, lh);
    s.tops.assign(count, 0.0f);
    s.body_dy.assign(count, 0.0f);
    // the time, trimmed; minutes since midnight when it reads as HH:MM (-1: not)
    const auto when_of = [](const ChatLine& l) {
        std::string w = l.stamp;
        while (!w.empty() && w.back() == ' ') w.pop_back();
        return w;
    };
    const auto minutes = [](std::string_view w) {
        if (w.size() < 5 || w[2] != ':' || !std::isdigit(static_cast<unsigned char>(w[0])) || !std::isdigit(static_cast<unsigned char>(w[1]))
            || !std::isdigit(static_cast<unsigned char>(w[3])) || !std::isdigit(static_cast<unsigned char>(w[4]))) return -1;
        return ((w[0] - '0') * 10 + (w[1] - '0')) * 60 + (w[3] - '0') * 10 + (w[4] - '0');
    };
    // an event's text, its time after it (dim)
    const auto event_text = [&](const ChatLine& l) {
        std::string t{split_tab(l.text).right};
        if (const std::string w = when_of(l); L.prefs.stamp && !w.empty()) t += "\x0f   \x03" + std::string{"30"} + w;
        return t;
    };
    float total = 6;   // a little air above the first line
    // following a conversation: the rest dims, or with follow_hides takes no room
    const std::vector<char> in_conv = conversation(s);
    const bool following = !s.follow.empty();
    const bool hiding = following && s.follow_hides;
    int pv = -1;   // the last line shown above this one
    for (std::size_t i = 0; i < count; ++i) {
        const ChatLine& l = s.lines[i];
        shapes[i] = line_shape(l);
        s.tops[i] = total;
        if (hiding && in_conv[i] == 0) { heights[i] = 0; continue; }
        const std::size_t p = pv >= 0 ? static_cast<std::size_t>(pv) : i;   // p == i: nothing shown above
        pv = static_cast<int>(i);
        const int rows = l.day ? 1 : shapes[i].kind == LineShape::message ? chat_rows(u, split_tab(l.text).right, right_w)
                                                                          : chat_rows(u, event_text(l), right_w);
        switch (shapes[i].kind) {
            case LineShape::day:
                heights[i] = lh + L.dense(26, 18);
                break;
            case LineShape::message: {
                const bool has_prev = p != i;
                const int m0 = has_prev ? minutes(when_of(s.lines[p])) : -1, m1 = minutes(when_of(l));
                const bool cont = has_prev && shapes[p].kind == LineShape::message && !s.lines[p].day
                                  && shapes[p].nick == shapes[i].nick
                                  && !(m0 >= 0 && m1 >= 0 && (m1 - m0 > L.prefs.group_gap || m1 < m0))   // a pause starts a new group
                                  && !(marker_shown && static_cast<int>(p) == s.marker_after);
                starts_group[i] = !cont;
                // a reply's quote above the text, the reactions under it
                const float reply_h = l.reply_nick.empty() ? 0.0f : lh + 2;
                const float react_h = l.reactions.empty() ? 0.0f : 30.0f;
                if (cont) { s.body_dy[i] = 1 + reply_h; heights[i] = reply_h + lh * static_cast<float>(rows) + react_h + 2; }
                else {
                    s.body_dy[i] = gap_top + head_h + reply_h;
                    heights[i] = gap_top + head_h + reply_h + lh * static_cast<float>(rows) + react_h + 2;
                }
                break;
            }
            default: {
                // runs of events (a MOTD, joins and parts) sit close together
                const bool run = p != i && shapes[p].kind != LineShape::message && shapes[p].kind != LineShape::day;
                s.body_dy[i] = run ? 1.0f : L.dense(6, 3);
                heights[i] = lh * static_cast<float>(rows) + (run ? 2.0f : L.dense(9, 5));
                break;
            }
        }
        if (marker_shown && static_cast<int>(i) == s.marker_after) heights[i] += 9;
        total += heights[i];
    }
    total += 8;
    const float view_h = s.scroll.viewport.y > 0 ? s.scroll.viewport.y : std::max(u.c.size.y, 600.0f);
    const float view_top = std::clamp(s.scroll.offset.y, 0.0f, std::max(total - view_h, 0.0f));
    const float lo = view_top - view_h, hi = view_top + 2 * view_h;
    std::size_t first = 0, last = count;
    while (first < count && s.tops[first] + heights[first] < lo) ++first;
    while (last > first && s.tops[last - 1] > hi) --last;

    s.urls.clear();
    s.reacts.clear();
    const std::string url_id = std::string{id} + "-url";
    const Rgb ink0 = L.pal.fg();
    const Rgb dim = ink0.fade(0.5f);
    const float small = std::round(L.ui_size * 0.82f);
    std::vector<Node> rows;
    rows.reserve(last - first + 3);
    rows.push_back((box() | height(first > 0 ? s.tops[first] : 6.0f)).build());
    for (std::size_t i = first; i < last; ++i) {
        if (hiding && in_conv[i] == 0) continue;
        ChatLine l = s.lines[i];
        const LineShape& sh = shapes[i];
        l.selected = l.selected || (!s.char_mode() && s.in_selection(static_cast<int>(i)));
        const float own_h = heights[i] - (marker_shown && static_cast<int>(i) == s.marker_after ? 9.0f : 0.0f);
        const Split sp = split_tab(l.text);
        const bool fold = l.fold > 0;
        Node row;
        if (sh.kind == LineShape::day) {
            const Rgb rule = ink0.fade(0.1f);
            row = (h(box() | height(1) | grow() | bg(rule),
                     h(text_owned(l.text) | font(small) | bold | fg(ink0.fade(0.6f))) | pad(3, 10) | radius(L.r(999)) | bg(ink0.fade(0.06f)),
                     box() | height(1) | grow() | bg(rule))
                   | gap(10) | align(Align::center) | pad(0, 18) | height(own_h) | fill_width()).build();
        } else {
            const bool is_msg = sh.kind == LineShape::message;
            const std::string right = is_msg ? std::string{sp.right} : event_text(l);
            Node body = chat_paragraph(u, right, l.selected, static_cast<int>(i) == s.hover_url_line,
                                       {url_id, static_cast<int>(i), &s.urls}, s.selected_cols(static_cast<int>(i)));
            body.style().layout.width = px(right_w);
            body.style().layout.grow = 0;
            if (const auto [c0, c1] = s.selected_cols(static_cast<int>(i)); c0 >= 0 && c1 > c0) {
                const std::string plain = strip_irc(right);
                const std::vector<int> st = wrap_starts(plain, static_cast<int>(right_w / std::max(space, 1.0f)));
                const int n = utf8_len(plain);
                std::vector<Node> layer;
                for (std::size_t r = 0; r < st.size(); ++r) {
                    const int rs = st[r], re = r + 1 < st.size() ? st[r + 1] : n;
                    const int a = std::max(c0, rs), b = std::min(c1, re);
                    if (b <= a) continue;
                    layer.push_back((box() | size(static_cast<float>(b - a) * space, lh) | radius(L.r(2)) | bg(L.pal.mark_bg())
                                     | absolute(static_cast<float>(a - rs) * space, static_cast<float>(r) * lh)).build());
                }
                layer.push_back(std::move(body));
                body = (z(std::move(layer)) | width(right_w)).build();
            }
            const std::string when = when_of(l);
            const bool head = is_msg && starts_group[i];
            // the sender's colour: the rail, the nick
            const Rgb ink = is_msg ? detail::left_ink(L, sp.left, sh.nick, L.pal[nick_color_index(sh.nick)]) : ink0;
            std::vector<Node> column;
            Node mark = gap_box(rail_w, 1);
            if (head) {
                std::vector<Node> hd;
                // the name: a click follows this person's conversations
                {
                    const bool hot = u.hov(std::string{id} + "-nick", i);
                    const bool followed = following && same_nick(sh.nick, s.follow);
                    Node nn = (h(text_owned(sh.nick) | font(L.ui_size) | bold | fg(ink)) | radius(L.r(3))
                               | bg(followed ? ink.fade(0.18f) : hot ? ink.fade(0.1f) : ink.fade(0.0f))).build();
                    nn.style().id = node_id(std::string{id} + "-nick", i);
                    nn.style().cursor = CursorShape::pointer;
                    hd.push_back(std::move(nn));
                }
                const auto badge = [&](std::string_view t, Rgb c) {
                    return (h(text_owned(std::string{t}) | font(std::round(L.ui_size * 0.72f)) | bold | fg(c))
                            | pad(0, 4) | height(14) | center | radius(L.r(3)) | bg(c.fade(0.14f))).build();
                };
                if (sh.prefix != 0)
                    hd.push_back(badge(sh.prefix == '@' ? "op" : sh.prefix == '+' ? "voice" : sh.prefix == '%' ? "halfop"
                                     : sh.prefix == '&' ? "admin" : "owner", ink));
                if (l.bot) hd.push_back(badge("bot", L.ui.selected_bg));
                // the time, beside the name
                if (L.prefs.stamp && !when.empty())
                    hd.push_back(Node(text_owned(when) | font(std::round(L.ui_size * 0.8f)) | fg(ink0.fade(0.45f))));
                column.push_back((h_list(std::move(hd), 7) | align(Align::center) | height(head_h)).build());
            } else if (fold) {
                // a folded run: a chevron on the rail, open or shut
                const bool hot = u.hov(std::string{id} + "-fold", i);
                mark = (h(text_owned(l.fold_open ? "\u25be" : "\u25b8") | font(std::round(L.ui_size * 0.9f))
                          | fg(ink0.fade(hot ? 0.9f : 0.5f))) | center | size(rail_w, lh)).build();
                body = (node(std::move(body)) | opacity(hot ? 1.0f : 0.62f)).build();
            } else if (!is_msg) {
                // events: joins, parts and actions get a mark on the rail; server text nothing
                const bool join = sp.left.find("-->") != std::string::npos, part = sp.left.find("<--") != std::string::npos;
                const bool act = sh.kind == LineShape::action;
                if (join || part || act) {
                    const Rgb mark_ink = join ? L.pal[3] : part ? L.pal[4] : L.ui.selected_bg;
                    const char* glyph = join ? "\u2192" : part ? "\u2190" : "\u2731";
                    mark = (h(text_owned(glyph) | font(std::round(L.ui_size * 0.8f)) | bold | fg(mark_ink)) | center | size(rail_w, lh)).build();
                }
                body = (node(std::move(body)) | opacity(act ? 1.0f : join || part ? 0.8f : 0.92f)).build();
            }
            // a reply: the message it answers, quoted above (a click goes to it)
            if (is_msg && !l.reply_nick.empty()) {
                const bool hot = u.hov(std::string{id} + "-reply", i);
                Node q = (h(text<"\u21aa"> | font(small) | fg(ink0.fade(0.5f)),
                            text_owned(l.reply_nick) | font(small) | bold | fg(L.pal[nick_color_index(l.reply_nick)]),
                            text_owned(l.reply_text.empty() ? std::string{"(a message no longer here)"} : l.reply_text)
                                | font(small) | fg(ink0.fade(hot ? 0.8f : 0.55f)) | ellipsis | grow(1, 1) | min_size(0, 0))
                          | gap(6) | align(Align::center) | height(lh) | width(right_w) | margin(0, 0, 2, 0)
                          | bg(hot ? ink0.fade(0.04f) : L.pal.bg().fade(0.0f))).build();
                q.style().id = node_id(std::string{id} + "-reply", i);
                q.style().cursor = CursorShape::pointer;
                column.push_back(std::move(q));
            }
            column.push_back(std::move(body));
            // reactions: a chip per emoji with its count; yours lit; a click adds or takes yours back
            if (is_msg && !l.reactions.empty()) {
                std::vector<Node> chips;
                for (const ChatReaction& r : l.reactions) {
                    const std::size_t k = s.reacts.size();
                    s.reacts.emplace_back(static_cast<int>(i), r.emoji);
                    const bool hot = u.hov(std::string{id} + "-react", k);
                    Node c = (h(text_owned(r.emoji) | font(L.ui_size), text_owned(std::to_string(r.count)) | font(small) | bold
                                                                     | fg(r.mine ? L.ui.selected_bg : ink0.fade(0.7f)))
                              | gap(5) | align(Align::center) | pad(0, 8) | height(22) | radius(L.r(999))
                              | bg(r.mine ? L.ui.selected_bg.fade(hot ? 0.24f : 0.16f) : ink0.fade(hot ? 0.12f : 0.07f))
                              | border(1, r.mine ? L.ui.selected_bg.fade(0.6f) : ink0.fade(0.08f))).build();
                    c.style().id = node_id(std::string{id} + "-react", k);
                    c.style().cursor = CursorShape::pointer;
                    chips.push_back(std::move(c));
                }
                column.push_back((h_list(std::move(chips), 6) | align(Align::center) | margin(4, 0, 4, 0)).build());
            }
            Node col = (v_list(std::move(column)) | align(Align::start)).build();
            const float top = head ? gap_top : is_msg ? 1.0f : s.body_dy[i];
            col.style().layout.margin.top = top;
            // the rail: a group's messages hang off one line in the sender's colour
            const float rail_top = head ? gap_top : 0.0f;   // continuous down a group
            // a glowing theme lights it like a neon tube
            Node tube = (box() | width(3) | fill_height() | radius(L.r(2)) | bg(L.glow() > 0.0f ? ink : ink.fade(l.mine ? 0.9f : 0.65f))).build();
            if (is_msg && L.glow() > 0.0f) tube.style().shadows[tube.style().shadow_count++] = Shadow{.blur = 2.0f + 5.0f * L.glow(), .color = ink.fade(0.55f * L.glow())};
            Node rail = is_msg ? (h(node(std::move(tube))) | width(rail_w)
                                    | height(own_h - rail_top) | margin(rail_top, 0, 0, 0)).build()
                               : (v(node(std::move(mark))) | width(rail_w) | margin(top, 0, 0, 0)).build();
            const bool hot_fold = fold && u.hov(std::string{id} + "-fold", i);
            row = (h(node(std::move(rail)), node(std::move(col)) | grow(1, 1) | min_size(0, 0))
                   | gap(col_gap) | align(Align::start) | pad(0, 14, 0, lead) | height(own_h) | fill_width()
                   | bg(l.selected ? L.pal.mark_bg() : hot_fold ? ink0.fade(0.04f) : L.pal.bg().fade(0.0f))).build();
            if (l.hilight && is_msg && !l.selected) {
                // it mentions you: a tint of the accent and its edge down the left
                row = (node(std::move(row)) | bg(L.ui.selected_bg.fade(L.dark ? 0.1f : 0.07f))
                       | inner_shadow(0, L.ui.selected_bg.fade(0.85f), {3, 0})).build();
            }
            if (fold) {
                row.style().id = node_id(std::string{id} + "-fold", i);
                row.style().cursor = CursorShape::pointer;
            }
        }
        // following someone: what isn't their conversation fades back
        if (following && in_conv[i] == 0) row = (node(std::move(row)) | opacity(0.22f)).build();
        rows.push_back(std::move(row));
        if (marker_shown && static_cast<int>(i) == s.marker_after) {
            const Rgb mk = L.pal[COL_MARKER];
            rows.push_back((h(node(paint::neon(L, (box() | height(1) | grow() | bg(mk)).build(), mk, 0.7f)),
                              node(paint::neon(L, (h(text<"NEW"> | font(std::round(L.ui_size * 0.7f)) | bold | fg(colors::white))
                                | pad(0, 5) | height(14) | center | radius(L.r(4)) | bg(mk)).build(), mk, 0.7f)))
                            | align(Align::center) | pad(0, 12, 0, lead) | height(9) | fill_width()).build());
        }
    }
    if (last < count) rows.push_back((box() | height(total - s.tops[last])).build());
    else rows.push_back(gap_box(1, 8));

    Node text_area = (v_list(std::move(rows)) | scroll(s.scroll) | fill_both() | clip).build();
    text_area.style().id = node_id(id);
    text_area.style().cursor = CursorShape::text;
    std::vector<Node> layers;
    layers.push_back(std::move(text_area));
    std::optional<Node> banner;
    if (following) {
        // what's followed, how much of it there is, and the way out
        int n = 0;
        for (std::size_t i = 0; i < count; ++i) n += in_conv[i] != 0 && !s.lines[i].nick.empty();
        const Rgb who = L.pal[nick_color_index(s.follow)];
        const bool hot = u.hov(std::string{id} + "-follow");
        Node stop = (h(text<"\u2715"> | font(std::round(L.ui_size * 0.85f)) | bold | fg(hot ? L.ui.selected_fg : ink0.fade(0.6f)))
                     | center | size(20, 20) | radius(L.r(999)) | bg(hot ? L.ui.selected_bg : ink0.fade(0.08f))).build();
        Node pill_ = (h(text<"Following"> | font(L.ui_size) | fg(ink0.fade(0.7f)),
                        text_owned(s.follow) | font(L.ui_size) | bold | fg(who),
                        text_owned(std::format("\u00b7 {} message{}{}", n, n == 1 ? "" : "s", s.follow_hides ? "" : " \u00b7 the rest dimmed"))
                            | font(std::round(L.ui_size * 0.9f)) | fg(ink0.fade(0.5f)),
                        node(std::move(stop)))
                      | gap(6) | align(Align::center) | pad(3, 6, 3, 12) | radius(L.r(999))
                      | bg(who.fade(0.1f)) | border(1, who.fade(0.45f))).build();
        pill_ = paint::neon(L, std::move(pill_), who, 0.6f);
        pill_.style().id = node_id(std::string{id} + "-follow");
        pill_.style().cursor = CursorShape::pointer;
        // a bar of its own over the chat, so it never covers a line
        banner = (h(spacer(), node(std::move(pill_)), spacer()) | align(Align::center) | pad(6, 10)
                  | inner_shadow(0, ink0.fade(0.08f), {0, -1})).build();
    }
    if (s.loading_older) {
        Node pill_ = (h(text<"Loading earlier messages\u2026"> | font(std::round(L.ui_size * 0.85f)) | fg(ink0.fade(0.8f)))
                      | pad(4, 12) | radius(L.r(999)) | bg(L.pal.bg()) | border(1, ink0.fade(0.12f)) | shadow(6, colors::black.fade(0.15f), {0, 2})).build();
        layers.push_back((v(h(spacer(), node(std::move(pill_)), spacer())) | pad(8) | size(pct(100), pct(100)) | absolute(0, 0)).build());
    }
    if (L.prefs.jump_button && s.scroll.scrollable_y() && !s.scroll.at_bottom()) {
        const bool hov = u.hov(id, 1);
        const std::string what = s.new_lines > 0
            ? "\u2193 " + std::to_string(s.new_lines) + (s.new_lines == 1 ? " new message" : " new messages")
            : std::string{"\u2193 Jump to latest"};
        Node pill_ = (h(text_owned(what) | font(L.ui_size) | bold | fg(L.ui.selected_fg)) | pad(5, 12) | radius(L.r(999))
                      | bg(hov ? lighten(L.ui.selected_bg, 0.06f) : L.ui.selected_bg)
                      | shadow(8, colors::black.fade(0.25f), {0, 2})).build();
        pill_ = paint::neon(L, std::move(pill_), L.ui.selected_bg);
        pill_.style().id = node_id(id, 1);
        pill_.style().cursor = CursorShape::pointer;
        layers.push_back((v(spacer(), h(spacer(), node(std::move(pill_)), spacer())) | pad(10) | size(pct(100), pct(100)) | absolute(0, 0)).build());
    }
    Node area = (z(std::move(layers)) | grow(1, 1) | min_size(0, 0) | fill_height()).build();
    if (banner) area = (v(node(std::move(*banner)), node(std::move(area))) | align(Align::stretch) | grow(1, 1) | min_size(0, 0) | fill_height()).build();
    return (h(node(std::move(area)), node(vscrollbar(u, s.scroll, L.pal.fg(), L.pal.bg(), std::string{id} + "-sb")))
            | fill_both() | bg(L.pal.bg())).build();
}

/// The chat box. The scroll region is id_of(id); the jump button id_of(id, 1).
///
/// `s` must live in the model: the scroll node points at s.scroll. `width`
/// is the text area's width -- rows are measured before they are placed, so
/// a wrapped line has to know its width up front to get its height right
/// (0: a guess from the frame).
[[nodiscard]] inline Node xtext(const Ui& u, std::string_view id, const ChatState& s, float area_width = 0) {
    if (u.L.prefs.chat_style == 1) return modern_chat(u, id, s, area_width);
    s.body_dy.clear();
    const Look& L = u.L;
    const float space = u.cell();
    float stamp_w = 0;
    const float indent = L.prefs.indent ? chat_indent(u, s.lines, stamp_w) : 0;
    const float lh = u.chat_line();
    const float area_w = (area_width > 0 ? area_width : u.c.size.x * 0.6f) - L.scrollbar_w();
    // the message column: what's right of the indent, less xtext's right margin
    const float right_w = std::max(area_w - (L.prefs.indent ? indent : 0.0f) - 8.0f, 40.0f);
    // remembered, so a press can be turned into a character
    s.text_x = L.prefs.indent ? indent : 1.0e9f;   // without the indent, selections take whole lines
    s.text_w = right_w;
    s.cell_w = space;
    s.line_h = lh;

    // Every line's height is known before anything is built (the font is
    // monospace), so only the lines near the viewport become nodes; spacers
    // stand in for the rest. 2000 lines of scrollback cost what 60 do.
    const std::size_t count = s.lines.size();
    const bool marker_shown = L.prefs.show_marker && s.marker_after >= 0;
    std::vector<float> heights(count, lh);
    s.tops.assign(count, 0.0f);
    float total = 0;
    for (std::size_t i = 0; i < count; ++i) {
        s.tops[i] = total;
        const ChatLine& l = s.lines[i];
        if (!l.day) heights[i] = lh * static_cast<float>(chat_rows(u, split_tab(l.text).right, right_w));
        if (marker_shown && static_cast<int>(i) == s.marker_after) heights[i] += 1;
        total += heights[i];
    }
    const float view_h = s.scroll.viewport.y > 0 ? s.scroll.viewport.y : std::max(u.c.size.y, 600.0f);
    const float view_top = std::clamp(s.scroll.offset.y, 0.0f, std::max(total - view_h, 0.0f));
    const float lo = view_top - view_h, hi = view_top + 2 * view_h;
    std::size_t first = 0, last = count;   // [first, last) are built
    while (first < count && s.tops[first] + heights[first] < lo) ++first;
    while (last > first && s.tops[last - 1] > hi) --last;

    s.urls.clear();
    const std::string url_id = std::string{id} + "-url";
    const std::vector<char> in_conv = conversation(s);   // following someone: the rest dims
    std::vector<Node> rows;
    rows.reserve(last - first + 3);
    if (first > 0) rows.push_back((box() | height(s.tops[first])).build());
    for (std::size_t i = first; i < last; ++i) {
        ChatLine l = s.lines[i];
        l.selected = l.selected || (!s.char_mode() && s.in_selection(static_cast<int>(i)));
        const Rgb row_bg = l.selected ? L.pal.mark_bg() : L.pal.bg().fade(0.0f);
        if (l.day) {
            rows.push_back((h(text_owned("\u2500\u2500 " + l.text + " \u2500\u2500") | font(L.text_size) | monospace
                              | fg(L.pal.fg().fade(0.55f)))
                            | center | height(lh) | fill_width()).build());
        } else {
            const Split sp = split_tab(l.text);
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
            Node right = chat_paragraph(u, sp.right, l.selected, static_cast<int>(i) == s.hover_url_line,
                                        {url_id, static_cast<int>(i), &s.urls}, s.selected_cols(static_cast<int>(i)));
            right.style().layout.width = px(right_w);
            right.style().layout.grow = 0;
            if (l.selected) right.style().fill = solid_fill(L.pal.mark_bg());
            if (const auto [c0, c1] = s.selected_cols(static_cast<int>(i)); c0 >= 0 && c1 > c0) {
                // the highlight: one rectangle per wrapped row, in whole cells
                const std::string plain = strip_irc(sp.right);
                const std::vector<int> starts = wrap_starts(plain, static_cast<int>(right_w / std::max(space, 1.0f)));
                const int n = utf8_len(plain);
                std::vector<Node> layer;
                for (std::size_t r = 0; r < starts.size(); ++r) {
                    const int rs = starts[r], re = r + 1 < starts.size() ? starts[r + 1] : n;
                    const int a = std::max(c0, rs), b = std::min(c1, re);
                    if (b <= a) continue;
                    layer.push_back((box() | size(static_cast<float>(b - a) * space, lh) | bg(L.pal.mark_bg())
                                     | absolute(static_cast<float>(a - rs) * space, static_cast<float>(r) * lh)).build());
                }
                layer.push_back(std::move(right));
                right = (z(std::move(layer)) | width(right_w)).build();
            }
            cells.push_back(std::move(right));
            const float row_h = heights[i] - (marker_shown && static_cast<int>(i) == s.marker_after ? 1.0f : 0.0f);
            Node row = (h_list(std::move(cells)) | align(Align::start) | fill_width() | min_size(0, row_h)).build();
            if (in_conv[i] == 0) row = (node(std::move(row)) | opacity(0.25f)).build();
            rows.push_back(std::move(row));
        }
        if (marker_shown && static_cast<int>(i) == s.marker_after) rows.push_back(hline(L.pal[COL_MARKER]));
    }
    if (last < count) rows.push_back((box() | height(total - s.tops[last])).build());

    Node text_area = (v_list(std::move(rows)) | scroll(s.scroll) | fill_both() | clip).build();
    text_area.style().id = node_id(id);
    text_area.style().cursor = CursorShape::text;   // it's text you can select; links show the hand

    std::vector<Node> layers;
    layers.push_back(std::move(text_area));
    // the separator, the whole height of the box
    if (L.prefs.indent && L.prefs.show_sep) {
        const float x = indent - std::floor((space + 1) / 2);
        if (L.modern() && L.glow() > 0.0f)   // a glowing theme lights it: a neon line down the chat
            layers.push_back(paint::neon(L, (box() | size(px(1), pct(100)) | bg(L.ui.selected_bg.fade(0.55f)) | absolute(x, 0)).build(),
                                         L.ui.selected_bg, 0.45f));
        else if (L.modern())
            layers.push_back((box() | size(px(1), pct(100)) | bg(L.pal.fg().fade(0.09f)) | absolute(x, 0)).build());
        else if (L.prefs.thin_sep)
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
        pill.style().cursor = CursorShape::arrow;
        layers.push_back((v(spacer(), h(spacer(), node(std::move(pill)))) | pad(4) | size(pct(100), pct(100)) | absolute(0, 0)).build());
    }
    Node area = (z(std::move(layers)) | grow(1, 1) | min_size(0, 0) | fill_height()).build();
    if (L.modern())
        return (h(node(std::move(area)) | pad(0, 0, 0, 4), node(vscrollbar(u, s.scroll, L.pal.fg(), L.pal.bg(), std::string{id} + "-sb")))
                | fill_both() | bg(L.pal.bg())).build();
    if (L.overlay_scrollbars) return frame(u, (node(std::move(area)) | fill_both() | bg(L.pal.bg())).build());
    return frame(u, (h(node(std::move(area)), node(vscrollbar(u, s.scroll, L.ui.fg, L.ui.bg, std::string{id} + "-sb")))
                     | fill_both() | bg(L.pal.bg())).build());
}

}  // namespace ircpp::ui
