#pragma once
// ircpp/utility.hpp — the utility windows (Window menu) and small dialogs
//
//   friends_list        "Friends List - ircpp"        400x250
//   friend_add_dialog   "Enter nickname to add:"
//   url_grabber         "URL Grabber - ircpp"         400x256
//   raw_log             "Raw Log (server) - ircpp"    640x320
//   plugins_window      "Plugins and Scripts - ircpp" 700x300
//   dcc_chat_list       "DCC Chat List - ircpp"       550x180
//   mentions_window     "Mentions - ircpp"            640x320
//   ignore_list         "Ignore list - ircpp"         700x300
//   join_dialog         "Connection Complete - ircpp"
//   jump_to             "Jump To"                     360x320
//   char_chart          "Character Chart"
//
// Every generic window is a vbox (spacing 0) holding the list and a SPREAD
// button box: homogeneous, each button >= 85px, centred in its share.

#include "dialog.hpp"
#include "listview.hpp"

#include <string>
#include <vector>

namespace ircpp::ui {

// ── Friends List ────────────────────────────────────────────────────────

struct Friend {
    std::string name, network = "Libera.Chat";
    bool online = false;
    std::string last_seen = "Never";
};

struct FriendsState {
    std::vector<Friend> friends;
    int selected = -1;
};

[[nodiscard]] inline Node friends_list(const Ui& u, const FriendsState& s) {
    ListState ls;
    for (std::size_t i = 0; i < s.friends.size(); ++i) {
        const Friend& f = s.friends[i];
        // later servers of the same friend leave the name blank
        const bool repeat = i > 0 && s.friends[i - 1].name == f.name;
        ls.rows.push_back({repeat ? "" : f.name, f.online ? "Online" : "Offline", f.network, f.last_seen});
        ls.row_ink.push_back({static_cast<int>(i), u.L.pal[f.online ? 3 : 4]});
    }
    if (s.selected >= 0) ls.selected = {s.selected};
    const bool sel = s.selected >= 0 && s.selected < static_cast<int>(s.friends.size());
    const bool online = sel && s.friends[static_cast<std::size_t>(s.selected)].online;
    return (v(node(list_view(u, "fr-list", "fr-head", {{"Name", 0, true}, {"Status", 70}, {"Network", 110}, {"Last Seen", 110}}, ls))
                  | grow(1, 1) | min_size(0, 0),
              node(spread_buttons(u, "fr-btn", {"Add...", "Remove", "Open Dialog"}, {true, sel, online})))
            | fill_both() | bg(u.L.ui.bg)).build();
}

/// The Add dialog: nick and networks in a grid, a note, Cancel / OK.
[[nodiscard]] inline Node friend_add_dialog(const Ui& u, std::string_view nick, std::string_view networks = "ALL") {
    const auto row = [&](std::string_view l, Node w) {
        return (h(label(u, l) | grow(1, 1), node(std::move(w)) | grow(1, 1)) | gap(8) | align(Align::center) | fill_width()).build();
    };
    Node body = (v(node(row("Enter nickname to add:", entry(u, "fa-entry", nick, {.focused = true}, 0))),
                   node(row("Notify on these networks:", entry(u, "fa-entry", networks, {}, 1))),
                   h(spacer() | grow(1, 1), node(Node(note(u, "Comma separated list of networks is accepted."))) | grow(1, 1)) | gap(8))
                 | gap(3) | pad(12) | fill_width()).build();
    return dialog_shell(u, "fa", std::move(body), {{"_Cancel"}, {"_OK", true}});
}

// ── URL Grabber ─────────────────────────────────────────────────────────

[[nodiscard]] inline Node url_grabber(const Ui& u, const std::vector<std::string>& urls, int selected,
                                      const ScrollState* scroll = nullptr, bool enabled = true) {
    ListState ls;
    if (!enabled) ls.rows.push_back({"URL Grabber is disabled."});
    else for (const auto& x : urls) ls.rows.push_back({x});
    if (selected >= 0 && enabled) ls.selected = {selected};
    ls.headers = false;
    ls.scroll = scroll;
    return (v(node(list_view(u, "ug-list", "ug-head", {{"URL", 0, true}}, ls)) | grow(1, 1) | min_size(0, 0),
              node(spread_buttons(u, "ug-btn", {"Clear", "Copy", "Save As..."})))
            | fill_both() | bg(u.L.ui.bg)).build();
}

// ── Raw Log ─────────────────────────────────────────────────────────────

struct RawLine {
    bool outbound = false;   ///< "<<" what we sent (colour 4), ">>" what came (colour 3)
    std::string text;
};

/// The raw protocol in the chat font and colours, `<<` / `>>` in front.
/// `scroll` must live in the model.
[[nodiscard]] inline Node raw_log(const Ui& u, const std::vector<RawLine>& lines, const ScrollState& sc) {
    const Look& L = u.L;
    std::vector<Node> rows;
    for (const RawLine& l : lines)
        rows.push_back((h(mono(u, l.outbound ? "<<" : ">>", L.pal[l.outbound ? 4 : 3]) | margin(0, 6, 0, 0),
                          mono(u, l.text, L.pal.fg()) | wrap_text | grow(1, 1) | min_size(0, 0))
                        | align(Align::start) | pad(0, 2) | fill_width()).build());
    Node area = (v_list(std::move(rows)) | scroll(sc) | grow(1, 1) | min_size(0, 0) | clip).build();
    area.style().id = node_id("raw");
    Node box_ = frame(u, (h(node(std::move(area)), node(vscrollbar(u, sc, L.ui.fg, L.ui.bg, "raw-sb")))
                          | fill_both() | bg(L.pal.bg())).build());
    return (v(node(std::move(box_)) | grow(1, 1) | min_size(0, 0),
              node(spread_buttons(u, "raw-btn", {"Clear Raw Log", "Save As..."}, {}, 4)))
            | fill_both() | bg(L.ui.bg)).build();
}

// ── Plugins and Scripts ─────────────────────────────────────────────────

[[nodiscard]] inline Node plugins_window(const Ui& u, const std::vector<std::vector<std::string>>& rows, int selected) {
    ListState ls;
    ls.rows = rows;
    if (selected >= 0) ls.selected = {selected};
    // nothing asks to expand, so the last (path) column takes the rest
    return (v(node(list_view(u, "pl-list", "pl-head", {{"Name", 0}, {"Version", 0}, {"File", 0}, {"Description", 0}, {"", 0, true}}, ls))
                  | grow(1, 1) | min_size(0, 0),
              node(spread_buttons(u, "pl-btn", {"_Load...", "_Unload", "_Reload"})))
            | fill_both() | bg(u.L.ui.bg)).build();
}

// ── DCC Chat List ───────────────────────────────────────────────────────

struct DccChat {
    std::string status, nick, recv, sent, start;
    bool queued_recv = false;   ///< a chat offered to us, waiting: Accept works
};

[[nodiscard]] inline Node dcc_chat_list(const Ui& u, const std::vector<DccChat>& chats, const std::vector<int>& selected) {
    ListState ls;
    for (const DccChat& c : chats) ls.rows.push_back({c.status, c.nick, c.recv, c.sent, c.start});
    ls.selected = selected;
    const bool any = !selected.empty();
    const bool accept = selected.size() > 1 ||
                        (selected.size() == 1 && selected[0] < static_cast<int>(chats.size()) &&
                         chats[static_cast<std::size_t>(selected[0])].queued_recv);
    return (v(node(list_view(u, "dc-list", "dc-head", {{"Status", 80}, {"Nick", 0, true}, {"Recv", 70, false, true},
                                                       {"Sent", 70, false, true}, {"Start Time", 150}}, ls))
                  | grow(1, 1) | min_size(0, 0),
              node(spread_buttons(u, "dc-btn", {"Abort", "Accept"}, {any, accept}, 2)))
            | gap(3) | pad(3) | fill_both() | bg(u.L.ui.bg)).build();
}

// ── Mentions ────────────────────────────────────────────────────────────

struct Mention {
    std::string when, where, who, message;
};

[[nodiscard]] inline Node mentions_window(const Ui& u, const std::vector<Mention>& m, int selected,
                                          const ScrollState* scroll = nullptr) {
    ListState ls;
    for (const Mention& x : m) ls.rows.push_back({x.when, x.where, x.who, strip_irc(x.message)});
    if (selected >= 0) ls.selected = {selected};
    ls.scroll = scroll;
    return (v(node(list_view(u, "mn-list", "mn-head", {{"When", 0}, {"Where", 0}, {"Who", 0}, {"Message", 0, true}}, ls))
                  | grow(1, 1) | min_size(0, 0),
              node(spread_buttons(u, "mn-btn", {"Clear"})))
            | fill_both() | bg(u.L.ui.bg)).build();
}

// ── Ignore list ─────────────────────────────────────────────────────────

struct IgnoreEntry {
    std::string mask;
    bool channel = true, priv = true, notice = true, ctcp = true, dcc = true, invite = true, unignore = false;
};

struct IgnoreStats { int channel = 0, priv = 0, notice = 0, ctcp = 0, invite = 0; };

/// The mask (editable in place), seven toggles, "Ignore Stats:" and the buttons.
[[nodiscard]] inline Node ignore_list(const Ui& u, const std::vector<IgnoreEntry>& ig, int selected, const IgnoreStats& st = {}) {
    const auto b = [](bool x) { return std::string{x ? "1" : "0"}; };
    ListState ls;
    for (const IgnoreEntry& e : ig)
        ls.rows.push_back({e.mask, b(e.channel), b(e.priv), b(e.notice), b(e.ctcp), b(e.dcc), b(e.invite), b(e.unignore)});
    if (selected >= 0) ls.selected = {selected};
    const auto tog = [](std::string t, float w) { return Column{std::move(t), w, false, false, true}; };
    Column mask{"Mask", 272, true};
    Node list = list_view(u, "ig-list", "ig-head",
                          {mask, tog("Channel", 66), tog("Private", 62), tog("Notice", 60), tog("CTCP", 52), tog("DCC", 48),
                           tog("Invite", 56), tog("Unignore", 72)}, ls);
    const auto stat = [&](std::string_view l, int n, std::size_t i) {
        return (h(label(u, l), node(entry(u, "ig-stat", std::to_string(n), {.sensitive = false, .width = 38}, i)))
                | gap(4) | align(Align::center)).build();
    };
    Node stats = labeled_frame(u, "Ignore Stats:",
                               (h(node(stat("Channel:", st.channel, 0)), node(stat("Private:", st.priv, 1)),
                                  node(stat("Notice:", st.notice, 2)), node(stat("CTCP:", st.ctcp, 3)),
                                  node(stat("Invite:", st.invite, 4)))
                                | gap(10) | align(Align::center)).build());
    return (v(node(std::move(list)) | grow(1, 1) | min_size(0, 0),
              node(std::move(stats)) | margin(5),
              node(spread_buttons(u, "ig-btn", {"Add...", "Delete", "Clear"}, {true, selected >= 0, !ig.empty()})))
            | fill_both() | bg(u.L.ui.bg)).build();
}

// ── Join Channel ("Connection Complete") ────────────────────────────────

struct JoinDialogState {
    std::string network = "Libera.Chat";
    int choice = 0;             ///< 0 nothing, 1 join, 2 channel list
    std::string channel = "#";
    bool always = true;
    bool entry_focused = false;
};

[[nodiscard]] inline Node join_dialog(const Ui& u, const JoinDialogState& s) {
    const Look& L = u.L;
    const auto hint = [&](std::string_view t) {
        return (node(Node(text_owned(std::string{t}) | font(L.ui_size * 0.833f) | fg(L.ui.fg) | wrap_text)) | margin(0, 0, 0, 24)).build();
    };
    // the network-workgroup icon, 48px: three screens on a wire
    const auto screen = [&](float x, float y) {
        return (box() | size(16, 12) | radius(2) | bg(hex(0x3d6ea8)) | border(1, hex(0x204a87)) | absolute(x, y)).build();
    };
    Node icon = (z(box() | size(48, 48),
                   box() | size(36, 2) | bg(L.ui.fg.fade(0.6f)) | absolute(6, 36),
                   box() | size(2, 14) | bg(L.ui.fg.fade(0.6f)) | absolute(23, 22),
                   node(screen(16, 6)), node(screen(0, 30)), node(screen(32, 30)))
                 | size(48, 48)).build();
    Node col = (v(text_owned("Connection to " + s.network + " complete.") | font(L.ui_size) | bold | fg(L.ui.fg) | margin(14, 0, 0, 0),
                  label(u, "In the server list window, no channel (chat room) has been entered to be automatically joined for this network.")
                      | wrap_text,
                  label(u, "What would you like to do next?"),
                  node(radio(u, "jd-choice", s.choice == 0, "_Nothing, I'll join a channel later.", true, 0)),
                  h(node(radio(u, "jd-choice", s.choice == 1, "_Join this channel:", true, 1)),
                    node(entry(u, "jd-chan", s.channel, {.focused = s.entry_focused})) | margin(0, 8)) | align(Align::center),
                  node(hint("If you know the name of the channel you want to join, enter it here.")),
                  node(radio(u, "jd-choice", s.choice == 2, "O_pen the channel list.", true, 2)),
                  node(hint("Retrieving the channel list may take a minute or two.")),
                  node(check(u, "jd-always", s.always, "_Always show this dialog after connecting.")))
                | gap(10) | pad(6) | grow(1, 1) | min_size(0, 0)).build();
    Node body = (h(node(std::move(icon)) | margin(0, 12), node(std::move(col))) | align(Align::start) | fill_width()).build();
    return dialog_shell(u, "jd", std::move(body), {{"_OK", true}});
}

// ── Jump To ─────────────────────────────────────────────────────────────

struct JumpToState {
    std::string query;
    std::vector<std::pair<std::string, std::string>> rows;   ///< (name, network); servers: network empty
    int selected = 0;
    int caret = -1, anchor = -1;          ///< the entry's caret and selection
    std::vector<float>* xs = nullptr;     ///< written: the entry's caret positions
};

/// The fuzzy score jumpto.c orders by: a prefix beats a word start beats a
/// substring beats letters in order; -1 doesn't match.
[[nodiscard]] inline int jump_score(std::string_view name, std::string_view q) {
    const auto low = [](std::string_view s) {
        std::string r{s};
        for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return r;
    };
    const std::string n = low(name), k = low(q);
    if (k.empty()) return 1;
    std::string bare = n;
    while (!bare.empty() && (bare[0] == '#' || bare[0] == '&')) bare.erase(0, 1);
    if (n.starts_with(k) || bare.starts_with(k)) return 1000 - static_cast<int>(n.size());
    if (const auto p = n.find(k); p != std::string::npos) return 500 - static_cast<int>(p);
    std::size_t j = 0;
    for (char c : n) if (j < k.size() && c == k[j]) ++j;
    return j == k.size() ? 100 - static_cast<int>(n.size()) : -1;
}

/// The rows that match, best first.
[[nodiscard]] inline std::vector<std::pair<std::string, std::string>> jump_matches(const JumpToState& s) {
    std::vector<std::pair<int, std::size_t>> scored;
    for (std::size_t i = 0; i < s.rows.size(); ++i)
        if (int sc = jump_score(s.rows[i].first, s.query); sc >= 0) scored.push_back({-sc, i});
    std::stable_sort(scored.begin(), scored.end());
    std::vector<std::pair<std::string, std::string>> out;
    for (auto [sc, i] : scored) out.push_back(s.rows[i]);
    return out;
}

[[nodiscard]] inline Node jump_to(const Ui& u, const JumpToState& s) {
    ListState ls;
    for (const auto& [name, net] : jump_matches(s)) ls.rows.push_back({name, net});
    if (!ls.rows.empty()) ls.selected = {std::clamp(s.selected, 0, static_cast<int>(ls.rows.size()) - 1)};
    ls.headers = false;
    EntryOpts o{.focused = true, .caret = s.caret, .xs = s.xs};
    if (s.anchor >= 0) { o.sel_from = s.anchor; o.sel_to = s.caret < 0 ? static_cast<int>(s.query.size()) : s.caret; }
    return (v(node(entry(u, "jt-entry", s.query, o)),
              node(list_view(u, "jt-list", "jt-head", {{"", 0, true}, {"", 0}}, ls)) | grow(1, 1) | min_size(0, 0))
            | gap(4) | pad(4) | fill_both() | bg(u.L.ui.bg)).build();
}

// ── Character Chart ─────────────────────────────────────────────────────

/// The chart's rows, as ascii.c lays them out (spaces are blank buttons).
[[nodiscard]] inline const std::vector<std::string>& char_chart_rows() {
    static const std::vector<std::string> r{
        "\u00a1\u00bf\u00a2\u00a3\u20ac\u00a5\u00a6\u00a7\u00a8\u00a9\u00ae\u00aa\u00ab\u00bb\u00ac\u00ad\u00af\u266a",
        "\u00ba\u00b9\u00b2\u00b3\u00b4\u00b5\u00de\u00fe\u00b6\u00b7\u00b8\u00b0\u00bc\u00bd\u00be\u00d7\u00b1\u00f7",
        "\u00c0\u00c1\u00c2\u00c3\u00c4\u00c5\u00c6\u0102\u0104 \u00c7\u0106\u010c\u0152 \u010e\u0110 ",
        "\u00e0\u00e1\u00e2\u00e3\u00e4\u00e5\u00e6\u0103\u0105 \u00e7\u0107\u010d\u0153 \u010f\u0111 ",
        "\u00c8\u00c9\u00ca\u00cb\u0118\u011a \u011e \u00cc\u00cd\u00ce\u00cf\u0130 \u0139\u013d\u0141",
        "\u00e8\u00e9\u00ea\u00eb\u0119\u011b \u011f \u00ec\u00ed\u00ee\u00ef\u0131 \u013a\u013e\u0142",
        "\u00d1\u0143\u0147 \u00d2\u00d3\u00d4\u00d5\u00d6\u00d8\u0150 \u0154\u0158 \u015a\u015e\u0160",
        "\u00f1\u0144\u0148 \u00f2\u00f3\u00f4\u00f5\u00f6\u00f8\u0151 \u0155\u0159 \u015b\u015f\u0161",
        " \u0162\u0164 \u00d9\u00da\u00db\u0172\u00dc\u016e\u0170 \u00dd\u00df\u0179\u017b\u017d",
        " \u0163\u0165 \u00f9\u00fa\u00fb\u0173\u00fc\u016f\u0171 \u00fd\u00ff \u017a\u017c\u017e",
        "\u0410\u0411\u0412\u0413\u0414\u0415\u0401\u0416\u0417\u0418\u0419\u041a\u041b\u041c\u041d\u041e\u041f\u0420",
        "\u0430\u0431\u0432\u0433\u0434\u0435\u0451\u0436\u0437\u0438\u0439\u043a\u043b\u043c\u043d\u043e\u043f\u0440",
        "\u0421\u0422\u0423\u0424\u0425\u0426\u0427\u0428\u0429\u042a\u042b\u042c\u042d\u042e\u042f",
        "\u0441\u0442\u0443\u0444\u0445\u0446\u0447\u0448\u0449\u044a\u044b\u044c\u044d\u044e\u044f",
    };
    return r;
}

namespace detail {
/// split UTF-8 into code points: (text, value)
[[nodiscard]] inline std::vector<std::pair<std::string, char32_t>> code_points(std::string_view s) {
    std::vector<std::pair<std::string, char32_t>> out;
    for (std::size_t i = 0; i < s.size();) {
        const auto c = static_cast<unsigned char>(s[i]);
        const std::size_t n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        char32_t v = n == 1 ? c : n == 2 ? (c & 0x1F) : n == 3 ? (c & 0x0F) : (c & 0x07);
        for (std::size_t k = 1; k < n && i + k < s.size(); ++k) v = (v << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
        out.push_back({std::string{s.substr(i, n)}, v});
        i += n;
    }
    return out;
}
}  // namespace detail

/// Flat 28x23 buttons, one per character; the hovered one is named under
/// the grid ("é U+00E9"). Buttons: id_of("chart", row * 32 + column).
[[nodiscard]] inline Node char_chart(const Ui& u) {
    const Chrome& k = u.L.ui;
    std::vector<Node> rows;
    std::string status = " ";
    const auto& chart = char_chart_rows();
    for (std::size_t r = 0; r < chart.size(); ++r) {
        std::vector<Node> cells;
        std::size_t c = 0;
        for (const auto& [ch, cp] : detail::code_points(chart[r])) {
            const std::size_t idx = r * 32 + c++;
            const bool hov = u.hov("chart", idx), down = u.prs("chart", idx);
            Node b = (h(text_owned(ch) | font(u.L.ui_size) | fg(k.fg)) | center | size(28, 23)
                      | bg(down ? k.fg.fade(0.16f) : hov ? k.fg.fade(0.08f) : k.bg.fade(0.0f))).build();
            if (ch != " ") {
                b.style().id = node_id("chart", idx);
                b.style().cursor = CursorShape::arrow;
                if (hov) {
                    char buf[16];
                    std::snprintf(buf, sizeof buf, " U+%04X", static_cast<unsigned>(cp));
                    status = ch + buf;
                }
            }
            cells.push_back(std::move(b));
        }
        rows.push_back(h_list(std::move(cells)).build());
    }
    rows.push_back((node(Node(dim_label(u, status))) | margin(6, 0, 0, 0)).build());
    return (v_list(std::move(rows)) | pad(5) | fill_both() | bg(k.bg)).build();
}

}  // namespace ircpp::ui
