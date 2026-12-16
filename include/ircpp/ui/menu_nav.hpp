#pragma once
// ircpp/ui/menu_nav.hpp — the main window's menus, driven by keys and clicks
//
// The menu bar's menus and the right-click popups are values in
// MainWindowState (which one is open, which row is lit). These functions move
// that state the way GTK menus move, and hand back the row that was
// ACTIVATED, so the caller decides what it does:
//
//   if (auto picked = ui::nav::key(win, Key::enter)) run(picked->label);

#include "main_window.hpp"

#include <optional>
#include <vector>

namespace ircpp::ui::nav {

/// The next row keyboard focus can land on, from `from`, going `dir`.
[[nodiscard]] inline int step(const std::vector<MenuEntry>& items, int from, int dir) {
    const int n = static_cast<int>(items.size());
    if (n == 0) return -1;
    int i = from;
    for (int k = 0; k < n; ++k) {
        i = i < 0 ? (dir > 0 ? 0 : n - 1) : (i + dir + n) % n;
        const MenuEntry& e = items[static_cast<std::size_t>(i)];
        if (e.kind != MenuEntry::separator && e.sensitive) return i;
    }
    return -1;
}

inline void close_menus(MainWindowState& w) {
    w.menu_open = -1;
    w.menu_hover = -1;
    w.sub_open = -1;
    w.menu_sub_hover = -1;
}

inline void close_popup(MainWindowState& w) {
    w.popup_at.reset();
    w.popup.clear();
    w.popup_hover = -1;
    w.popup_sub = -1;
    w.popup_sub_hover = -1;
    w.popup_sub2 = -1;
}

inline void open_popup(MainWindowState& w, std::vector<MenuEntry> items, Vec2 at) {
    close_popup(w);
    close_menus(w);
    w.popup = std::move(items);
    w.popup_at = at;
}

[[nodiscard]] inline bool any_open(const MainWindowState& w) noexcept { return w.menu_open >= 0 || w.popup_at.has_value(); }

/// A click on row `i` of the open menu bar menu (level 0) or its submenu (1).
/// Opens a submenu, or returns the activated row and closes everything.
[[nodiscard]] inline std::optional<MenuEntry> click_menu(MainWindowState& w, int level, int i) {
    const auto menus = main_menu(w.menu);
    if (w.menu_open < 0 || w.menu_open >= static_cast<int>(menus.size())) return std::nullopt;
    const auto& items = menus[static_cast<std::size_t>(w.menu_open)].items;
    if (level == 0) {
        if (i < 0 || i >= static_cast<int>(items.size())) return std::nullopt;
        const MenuEntry& e = items[static_cast<std::size_t>(i)];
        if (e.kind == MenuEntry::submenu) { w.sub_open = i; w.menu_sub_hover = -1; return std::nullopt; }
        if (e.kind == MenuEntry::separator || !e.sensitive) return std::nullopt;
        MenuEntry out = e;
        close_menus(w);
        return out;
    }
    if (w.sub_open < 0) return std::nullopt;
    const auto& sub = items[static_cast<std::size_t>(w.sub_open)].sub;
    if (i < 0 || i >= static_cast<int>(sub.size())) return std::nullopt;
    MenuEntry out = sub[static_cast<std::size_t>(i)];
    if (out.kind == MenuEntry::separator || !out.sensitive) return std::nullopt;
    close_menus(w);
    return out;
}

/// A click on row `i` of the popup (level 0), its submenu (1) or that one's (2).
[[nodiscard]] inline std::optional<MenuEntry> click_popup(MainWindowState& w, int level, int i) {
    const std::vector<MenuEntry>* items = &w.popup;
    if (level >= 1) {
        if (w.popup_sub < 0) return std::nullopt;
        items = &w.popup[static_cast<std::size_t>(w.popup_sub)].sub;
    }
    if (level >= 2) {
        if (w.popup_sub2 < 0) return std::nullopt;
        items = &(*items)[static_cast<std::size_t>(w.popup_sub2)].sub;
    }
    if (i < 0 || i >= static_cast<int>(items->size())) return std::nullopt;
    const MenuEntry& e = (*items)[static_cast<std::size_t>(i)];
    if (e.kind == MenuEntry::submenu) {
        if (level == 0) { w.popup_sub = i; w.popup_sub_hover = -1; w.popup_sub2 = -1; }
        else if (level == 1) { w.popup_sub_hover = i; w.popup_sub2 = i; }
        return std::nullopt;
    }
    if (e.kind == MenuEntry::separator || !e.sensitive) return std::nullopt;
    MenuEntry out = e;
    close_popup(w);
    return out;
}

/// Arrow keys, Enter and F10 in the menus. Returns the row Enter activated.
[[nodiscard]] inline std::optional<MenuEntry> key(MainWindowState& w, Key k) {
    if (w.popup_at) {
        auto& items = w.popup;
        const bool in_sub = w.popup_sub >= 0 && w.popup_sub_hover >= 0;
        const auto* sub = w.popup_sub >= 0 ? &items[static_cast<std::size_t>(w.popup_sub)].sub : nullptr;
        if (k == Key::down || k == Key::up) {
            const int d = k == Key::down ? 1 : -1;
            if (in_sub) w.popup_sub_hover = step(*sub, w.popup_sub_hover, d);
            else { w.popup_hover = step(items, w.popup_hover, d); w.popup_sub = -1; }
        } else if (k == Key::right) {
            if (!in_sub && w.popup_hover >= 0 && items[static_cast<std::size_t>(w.popup_hover)].kind == MenuEntry::submenu) {
                w.popup_sub = w.popup_hover;
                w.popup_sub_hover = step(items[static_cast<std::size_t>(w.popup_sub)].sub, -1, 1);
            } else if (in_sub && (*sub)[static_cast<std::size_t>(w.popup_sub_hover)].kind == MenuEntry::submenu) {
                w.popup_sub2 = w.popup_sub_hover;
            }
        } else if (k == Key::left) {
            if (w.popup_sub2 >= 0) w.popup_sub2 = -1;
            else if (in_sub) { w.popup_sub = -1; w.popup_sub_hover = -1; }
        } else if (k == Key::enter) {
            if (in_sub) return click_popup(w, 1, w.popup_sub_hover);
            if (w.popup_hover >= 0) return click_popup(w, 0, w.popup_hover);
        } else if (k == Key::escape) {
            close_popup(w);
        }
        return std::nullopt;
    }
    const auto menus = main_menu(w.menu);
    const int n = static_cast<int>(menus.size());
    if (k == Key::f10) {
        if (w.menu_open >= 0) { close_menus(w); return std::nullopt; }
        w.menu_open = 0;
        w.menu_hover = step(menus[0].items, -1, 1);
        return std::nullopt;
    }
    if (w.menu_open < 0 || w.menu_open >= n) return std::nullopt;
    if (k == Key::escape) { close_menus(w); return std::nullopt; }
    const auto& items = menus[static_cast<std::size_t>(w.menu_open)].items;
    const bool in_sub = w.sub_open >= 0 && w.menu_sub_hover >= 0;
    if (k == Key::down || k == Key::up) {
        const int d = k == Key::down ? 1 : -1;
        if (in_sub) w.menu_sub_hover = step(items[static_cast<std::size_t>(w.sub_open)].sub, w.menu_sub_hover, d);
        else { w.menu_hover = step(items, w.menu_hover, d); w.sub_open = -1; }
    } else if (k == Key::right) {
        if (!in_sub && w.menu_hover >= 0 && items[static_cast<std::size_t>(w.menu_hover)].kind == MenuEntry::submenu) {
            w.sub_open = w.menu_hover;
            w.menu_sub_hover = step(items[static_cast<std::size_t>(w.sub_open)].sub, -1, 1);
        } else {
            w.menu_open = (w.menu_open + 1) % n;
            w.sub_open = -1;
            w.menu_sub_hover = -1;
            w.menu_hover = step(menus[static_cast<std::size_t>(w.menu_open)].items, -1, 1);
        }
    } else if (k == Key::left) {
        if (in_sub) { w.sub_open = -1; w.menu_sub_hover = -1; }
        else {
            w.menu_open = (w.menu_open + n - 1) % n;
            w.sub_open = -1;
            w.menu_hover = step(menus[static_cast<std::size_t>(w.menu_open)].items, -1, 1);
        }
    } else if (k == Key::enter) {
        if (in_sub) return click_menu(w, 1, w.menu_sub_hover);
        if (w.menu_hover >= 0) {
            if (items[static_cast<std::size_t>(w.menu_hover)].kind == MenuEntry::submenu) {
                w.sub_open = w.menu_hover;
                w.menu_sub_hover = step(items[static_cast<std::size_t>(w.sub_open)].sub, -1, 1);
                return std::nullopt;
            }
            return click_menu(w, 0, w.menu_hover);
        }
    }
    return std::nullopt;
}

}  // namespace ircpp::ui::nav
