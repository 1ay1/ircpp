#pragma once
// ircpp/main_window.hpp — the whole main window
//
//   ┌ menu bar ─────────────────────────────────────────────┐  3px under it
//   │ tree    │ topic bar [modes]                  │ 3 ops… │
//   │ (left   │ chat (xtext)                       │ user   │
//   │  pane)  │ [search bar] [reply bar]           │ list   │
//   │         │ [nick] [input box             ]    │ meters │
//   │         │ typing…                            │ buttons│
//   └─────────┴────────────────────────────────────┴────────┘
//
// Panes are split by 1px @borders handles; the switcher and the user list go
// where gui_tab_pos / gui_ulist_pos put them, sharing a side stacked (a
// vertical pane). Tabs at the top or bottom span the window. The chat column
// is a box with 3px spacing; the user list column 1px.

#include "chanview.hpp"
#include "cmdpopup.hpp"
#include "inputbar.hpp"
#include "menu.hpp"
#include "userlist.hpp"
#include "xtext.hpp"

#include <optional>
#include <string>
#include <vector>

namespace ircpp {

struct SessionView {
    enum Type { server, channel, dialog } type = channel;
    std::string network = "Libera.Chat";
    std::string topic;
    std::string modes = "+nt";
    ChatState chat;
    std::vector<User> users;
    std::vector<int> user_sel;
    InputState input;
    ModeState mode_state;
    bool search_open = false;
    SearchState search;
    bool reply_open = false;
    std::string reply_nick, reply_quote;
    bool cmd_open = false;
    CmdPopupState cmd;
    float lag = 0.12f, throttle = 0.0f;
};

struct MainWindowState {
    std::vector<ChanItem> chans;
    int current = 1;
    SessionView sess;
    MenuState menu;
    int menu_open = -1, menu_hover = -1, sub_open = -1;
    std::vector<std::string> ulist_buttons{"Op", "DeOp", "Ban", "Kick", "Sendfile", "Dialog"};
    bool tabs_overflow = false;
    std::optional<Vec2> popup_at;           ///< a right-click menu, where it was asked for
    std::vector<MenuEntry> popup;
    int popup_hover = -1, popup_sub = -1;
};

/// The window title: "nick @ network / #chan (+nt) - ircpp".
[[nodiscard]] inline std::string window_title(const Look& L, const MainWindowState& s) {
    (void)L;
    const SessionView& sv = s.sess;
    const std::string name = s.current >= 0 && s.current < static_cast<int>(s.chans.size())
                           ? s.chans[static_cast<std::size_t>(s.current)].name : std::string{};
    switch (sv.type) {
        case SessionView::server:  return sv.input.nick + " @ " + sv.network + " - ircpp";
        case SessionView::dialog:  return "Dialog with " + name + " @ " + sv.network + " - ircpp";
        case SessionView::channel: break;
    }
    return sv.input.nick + " @ " + sv.network + " / " + name + " (" + sv.modes + ") - ircpp";
}

namespace detail {

[[nodiscard]] inline Node pane_handle_v(const Ui& u) { return vline(u.L.ui.borders); }
[[nodiscard]] inline Node pane_handle_h(const Ui& u) { return hline(u.L.ui.borders); }

/// y of row `i` in a menu popup
[[nodiscard]] inline float menu_row_y(const Ui& u, const std::vector<MenuEntry>& items, int i) {
    float y = 1;   // the border
    for (int k = 0; k < i && k < static_cast<int>(items.size()); ++k)
        y += items[static_cast<std::size_t>(k)].kind == MenuEntry::separator ? 1.0f : menu_row_height(u);
    return y;
}

[[nodiscard]] inline float menu_width(const Ui& u, const std::vector<MenuEntry>& items) {
    float w = 160;
    for (const MenuEntry& e : items) {
        float x = 30 + u.advance(mnemonic_strip(e.label), u.L.ui_size, false) + 8;
        if (!e.accel.empty()) x += 24 + u.advance(e.accel, u.L.ui_size, false);
        if (e.kind == MenuEntry::submenu) x += 30;
        w = std::max(w, std::ceil(x) + 2);
    }
    return w;
}

}  // namespace detail

/// A popup menu with its open submenu beside it, at (x, y) in the window.
[[nodiscard]] inline std::vector<Node> menu_layers(const Ui& u, std::string_view id, std::string_view id_sub,
                                                   const std::vector<MenuEntry>& items, Vec2 at, int hover, int sub) {
    std::vector<Node> out;
    const float w = detail::menu_width(u, items);
    Node m = menu_popup(u, id, items, {.hovered = hover, .open_sub = sub});
    m.style().layout.width = px(w);
    out.push_back((node(std::move(m)) | absolute(at.x, at.y)).build());
    if (sub >= 0 && sub < static_cast<int>(items.size()) && items[static_cast<std::size_t>(sub)].kind == MenuEntry::submenu) {
        const auto& sitems = items[static_cast<std::size_t>(sub)].sub;
        Node sm = menu_popup(u, id_sub, sitems, {});
        sm.style().layout.width = px(detail::menu_width(u, sitems));
        out.push_back((node(std::move(sm)) | absolute(at.x + w - 2, at.y + detail::menu_row_y(u, items, sub) - 1)).build());
    }
    return out;
}

/// The chat column: topic bar, chat, search/reply bars, input row.
[[nodiscard]] inline Node chat_column(const Ui& u, const MainWindowState& s, float width_px) {
    const Look& L = u.L;
    const SessionView& sv = s.sess;
    std::vector<Node> col;
    if (sv.type != SessionView::server && L.prefs.topicbar && s.menu.topicbar)
        col.push_back(topic_bar(u, "topic", "modes", sv.topic, sv.type == SessionView::channel && s.menu.mode_buttons, sv.mode_state));
    else if (sv.type == SessionView::server && s.menu.mode_buttons)
        col.push_back(topic_bar(u, "topic", "modes", {}, true, sv.mode_state));
    col.push_back((node(xtext(u, "chat", sv.chat, width_px - 2)) | grow(1, 1) | min_size(0, 0)).build());
    if (sv.search_open) col.push_back(search_bar(u, "search", sv.search));
    if (sv.reply_open) col.push_back(reply_bar(u, "reply", sv.reply_nick, sv.reply_quote));
    col.push_back(input_row(u, "input", "nick", sv.input));
    Node column = (v_list(std::move(col), 3) | fill_both()).build();
    if (!sv.cmd_open) return column;
    // the "/" list sits right on top of the input row
    const float input_h = 24 + (sv.input.typing.empty() ? 0.0f : std::round(L.ui_size * 1.25f) + 1);
    std::vector<Node> layers;
    layers.push_back(std::move(column));
    layers.push_back((v(spacer(), node(cmd_popup(u, "cmd", sv.cmd, 520)), strut(input_h + 3))
                      | pad(0, 0, 0, L.prefs.input_nick ? std::round(u.advance(sv.input.nick, L.ui_size, false)) + 11 : 0.0f)
                      | size(pct(100), pct(100)) | absolute(0, 0)).build());
    return z(std::move(layers)).build();
}

/// The user list column.
[[nodiscard]] inline Node user_column(const Ui& u, const MainWindowState& s) {
    const Look& L = u.L;
    const SessionView& sv = s.sess;
    int ops = 0;
    for (const User& usr : sv.users) ops += usr.prefix >= Prefix::op;
    std::vector<Node> col;
    if (L.prefs.ulist_count) col.push_back(user_count(u, ops, static_cast<int>(sv.users.size())));
    col.push_back((node(frame(u, user_list(u, "ulist", sv.users, sv.user_sel))) | grow(1, 1) | min_size(0, 0)).build());
    col.push_back(meters(u, sv.lag, sv.throttle));
    if (L.prefs.ulist_buttons || s.menu.ulist_buttons) col.push_back(userlist_buttons(u, "ulbtn", s.ulist_buttons));
    return (v_list(std::move(col), 1) | fill_both()).build();
}

/// The whole window, sized to the frame. `s` must live in the model (the chat
/// box scrolls s.sess.chat.scroll in place).
[[nodiscard]] inline Node main_window(const Ui& u, const MainWindowState& s) {
    const Look& L = u.L;
    const Prefs& p = L.prefs;
    const bool tree = s.menu.tree;
    const bool user_shown = s.menu.userlist && !p.ulist_hide && s.sess.type == SessionView::channel;

    // where things go: 1 left-upper 2 left-lower 3 right-upper 4 right-lower 5 top 6 bottom 7 hidden
    int tab_pos = p.tab_pos;
    if (tree && (tab_pos == 5 || tab_pos == 6)) tab_pos = 1;
    int ul_pos = p.ulist_pos < 1 || p.ulist_pos > 4 ? 3 : p.ulist_pos;
    if (tab_pos == ul_pos) tab_pos = ul_pos == 3 ? 4 : 3;

    Node switcher = tree ? frame(u, chan_tree(u, "tree-row", "tree-exp", s.chans, s.current))
                         : chan_tabs(u, "tab", "tabctl", s.chans, s.current,
                                     {.vertical = tab_pos <= 4, .overflow = s.tabs_overflow});
    std::vector<Node> left, right;
    const auto put = [&](int pos, Node n) {
        if (pos == 1) left.insert(left.begin(), std::move(n));
        else if (pos == 2) left.push_back(std::move(n));
        else if (pos == 3) right.insert(right.begin(), std::move(n));
        else if (pos == 4) right.push_back(std::move(n));
    };
    std::optional<Node> strip;
    if (tab_pos >= 1 && tab_pos <= 4) put(tab_pos, std::move(switcher));
    else if (tab_pos == 5 || tab_pos == 6) strip = std::move(switcher);
    if (user_shown) put(ul_pos, user_column(u, s));

    const auto side = [&](std::vector<Node> parts, float width_px) {
        std::vector<Node> stacked;
        for (std::size_t i = 0; i < parts.size(); ++i) {
            if (i > 0) stacked.push_back(detail::pane_handle_h(u));
            stacked.push_back((node(std::move(parts[i])) | grow(1, 1) | min_size(0, 0)).build());
        }
        return (v_list(std::move(stacked)) | width(width_px) | fill_height()).build();
    };
    std::vector<Node> panes;
    float chat_w = u.c.size.x;
    if (!left.empty()) {
        panes.push_back(side(std::move(left), p.pane_left));
        panes.push_back(detail::pane_handle_v(u));
        chat_w -= p.pane_left + 1;
    }
    if (!right.empty()) chat_w -= std::max(p.pane_right, 80.0f) + 1;
    panes.push_back((node(chat_column(u, s, chat_w)) | grow(1, 1) | min_size(0, 0)).build());
    if (!right.empty()) {
        panes.push_back(detail::pane_handle_v(u));
        panes.push_back(side(std::move(right), std::max(p.pane_right, 80.0f)));
    }
    Node body = (h_list(std::move(panes)) | grow(1, 1) | min_size(0, 0) | fill_width()).build();

    std::vector<Node> rows;
    const auto menus = main_menu(s.menu);
    if (s.menu.menubar) {
        rows.push_back(menubar(u, "menubar", menus, s.menu_open));
        rows.push_back(gap_box(1, 3));
    }
    if (strip && tab_pos == 5) { rows.push_back(std::move(*strip)); rows.push_back(gap_box(1, 2)); }
    rows.push_back(std::move(body));
    if (strip && tab_pos == 6) { rows.push_back(gap_box(1, 3)); rows.push_back(std::move(*strip)); }

    std::vector<Node> layers;
    layers.push_back((v_list(std::move(rows)) | fill_both() | bg(L.ui.bg)).build());
    if (s.menu.menubar && s.menu_open >= 0 && s.menu_open < static_cast<int>(menus.size())) {
        float x = 0;
        for (int i = 0; i < s.menu_open; ++i) x += menubar_item_width(u, menus[static_cast<std::size_t>(i)].title);
        for (Node& n : menu_layers(u, "menu", "submenu", menus[static_cast<std::size_t>(s.menu_open)].items,
                                   {x, menubar_height(u)}, s.menu_hover, s.sub_open))
            layers.push_back(std::move(n));
    }
    if (s.popup_at)
        for (Node& n : menu_layers(u, "popup", "popup-sub", s.popup, *s.popup_at, s.popup_hover, s.popup_sub))
            layers.push_back(std::move(n));
    return (z(std::move(layers)) | fill_both()).build();
}

}  // namespace ircpp
