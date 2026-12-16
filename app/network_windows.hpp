#pragma once
// app/network_windows.hpp — the Network List and Edit Network, as functions of the Model
//
// The two windows edit Model::networks and Model::user. Their view states
// (ui::NetworkListState, ui::NetworkEditState) are refreshed from those
// after every change, so the windows never hold data of their own.

#include "model.hpp"

#include <ircpp/ui/input_edit.hpp>

#include <algorithm>
#include <charconv>
#include <cctype>
#include <format>
#include <string>

namespace ircpp::app::networks {

// ── saving ──────────────────────────────────────────────────────────────

[[nodiscard]] inline core::Settings settings_of(const Model& m) {
    core::Settings s;
    s.user = m.user;
    s.networks = m.networks;
    s.skip_network_list = m.skip_network_list;
    s.favourites_only = m.netlist.favourites_only;
    s.dark = m.dark;
    s.theme = m.theme;
    s.tree = m.win.menu.tree;
    s.userlist = m.win.menu.userlist;
    s.topicbar = m.win.menu.topicbar;
    s.menubar = m.win.menu.menubar;
    s.pane_left = m.prefs.pane_left;
    s.pane_right = m.prefs.pane_right;
    s.formats = m.client.formats();
    s.ignores = m.client.ignores;
    s.friends = m.client.friends;
    s.prefs = m.tools.prefs.values;
    for (const auto& [name, rows] : m.tools.lists) {
        std::vector<std::string> flat;
        for (const auto& r : rows) {
            std::string line;
            for (std::size_t i = 0; i < r.size(); ++i) (line += i ? "\t" : "") += r[i];
            flat.push_back(std::move(line));
        }
        s.lists.emplace_back(name, std::move(flat));
    }
    return s;
}

inline void apply_settings(Model& m, const core::Settings& s) {
    m.user = s.user;
    if (!s.networks.empty()) m.networks = s.networks;
    m.skip_network_list = s.skip_network_list;
    m.netlist.skip = s.skip_network_list;
    m.netlist.favourites_only = s.favourites_only;
    m.dark = s.dark;
    if (!s.theme.empty()) m.theme = s.theme;
    m.win.menu.tree = s.tree;
    m.win.menu.userlist = s.userlist;
    m.win.menu.topicbar = s.topicbar;
    m.win.menu.menubar = s.menubar;
    m.prefs.pane_left = s.pane_left;
    m.prefs.pane_right = s.pane_right;
    if (!s.formats.empty()) m.client.formats() = s.formats;
    m.client.ignores = s.ignores;
    for (const std::string& f : s.friends) (void)m.client.add_friend(f);
    m.tools.prefs.values = s.prefs;
    m.tools.lists.clear();
    for (const auto& [name, flat] : s.lists) {
        std::vector<std::vector<std::string>> rows;
        for (const std::string& line : flat) {
            std::vector<std::string> cells;
            std::size_t at = 0;
            for (std::size_t tab = line.find('\t'); ; tab = line.find('\t', at)) {
                cells.push_back(line.substr(at, tab == std::string::npos ? std::string::npos : tab - at));
                if (tab == std::string::npos) break;
                at = tab + 1;
            }
            rows.push_back(std::move(cells));
        }
        m.tools.lists.emplace_back(name, std::move(rows));
    }
}

/// Write the settings file, if this run has one. A failure is printed in
/// the front session: losing settings silently is worse than a message.
inline void save(Model& m) {
    if (!m.settings_file) return;
    if (const auto r = core::save_settings(settings_of(m), *m.settings_file); !r)
        (void)m.client.input(m.client.focused(), "/echo can't save settings: " + r.error(), core::Clock::now());
}

// ── the Network List ────────────────────────────────────────────────────

[[nodiscard]] inline std::string lower(std::string_view s) {
    std::string r{s};
    for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return r;
}

/// The network a row of the list shows (nothing past the end).
[[nodiscard]] inline std::optional<std::size_t> network_at(const Model& m, int row) {
    if (row < 0 || row >= static_cast<int>(m.netlist_rows.size())) return std::nullopt;
    return static_cast<std::size_t>(m.netlist_rows[static_cast<std::size_t>(row)]);
}

inline void refresh_list(Model& m) {
    NetworkListState& nl = m.netlist;
    nl.nick1 = m.user.nick1;
    nl.nick2 = m.user.nick2;
    nl.nick3 = m.user.nick3;
    nl.user = m.user.user;
    nl.skip = m.skip_network_list;
    nl.networks.clear();
    nl.favourites.clear();
    m.netlist_rows.clear();
    const std::string want = lower(nl.filter);
    for (std::size_t i = 0; i < m.networks.size(); ++i) {
        const core::NetworkConfig& n = m.networks[i];
        if (nl.favourites_only && !n.favourite) continue;
        if (!want.empty() && !lower(n.name).contains(want)) continue;
        if (n.favourite) nl.favourites.push_back(static_cast<int>(nl.networks.size()));
        nl.networks.push_back(n.name);
        m.netlist_rows.push_back(static_cast<int>(i));
    }
    nl.selected = std::clamp(nl.selected, 0, std::max(static_cast<int>(nl.networks.size()) - 1, 0));
    if (m.field != Field::rename) nl.edit_row = -1;
    nl.focus = m.field == Field::nick1 ? 0 : m.field == Field::nick2 ? 1 : m.field == Field::nick3 ? 2
             : m.field == Field::user ? 3 : m.field == Field::find ? 4 : -1;
    nl.caret = m.field_caret;
    nl.anchor = m.field_anchor;
}

// ── Edit Network ────────────────────────────────────────────────────────

[[nodiscard]] inline std::string server_label(const core::NetworkConfig& n) {
    return std::format("{}/{}{}", n.host, n.tls ? "+" : "", n.port);
}

/// "host/port", "host/+port" (TLS) or "host": back into the config.
inline void parse_server(core::NetworkConfig& n, std::string_view s) {
    const auto slash = s.find('/');
    n.host = s.substr(0, slash);
    if (slash == std::string_view::npos) return;
    std::string_view port = s.substr(slash + 1);
    if (port.starts_with('+')) { n.tls = true; port.remove_prefix(1); }
    std::uint16_t p = 0;
    if (std::from_chars(port.data(), port.data() + port.size(), p).ec == std::errc{} && p != 0) n.port = p;
}

inline void refresh_editor(Model& m) {
    if (!m.editing || *m.editing >= m.networks.size()) { m.editing.reset(); return; }
    const core::NetworkConfig& n = m.networks[*m.editing];
    NetworkEditState& e = m.netedit;
    e.name = n.name;
    e.servers = {server_label(n)};
    e.autojoin.clear();
    for (const std::string& a : n.autojoin) {
        const auto sp = a.find(' ');
        e.autojoin.push_back({a.substr(0, sp), sp == std::string::npos ? std::string{} : a.substr(sp + 1)});
    }
    e.commands = n.commands;
    e.autoconnect = n.autoconnect;
    e.ssl = n.tls;
    e.invalid_certs = !n.verify_tls;
    e.global_info = n.use_global_identity;
    e.nick = n.use_global_identity ? m.user.nick1 : n.nick;
    e.nick2 = n.use_global_identity ? m.user.nick2 : n.nick2;
    e.real = n.use_global_identity ? m.user.realname : n.realname;
    e.user = n.use_global_identity ? m.user.user : n.user;
    e.password = n.sasl_password.empty() ? n.password : n.sasl_password;
    e.login = n.sasl_password.empty() && !n.password.empty() ? "Server password (/PASS password)" : "SASL (username + password)";
    e.focus = m.field == Field::ne_nick ? 0 : m.field == Field::ne_nick2 ? 1 : m.field == Field::ne_real ? 2
            : m.field == Field::ne_user ? 3 : m.field == Field::ne_password ? 4 : -1;
    e.caret = m.field_caret;
    e.anchor = m.field_anchor;
    if (m.field != Field::ne_cell) { e.edit_row = -1; e.edit_col = -1; }
    const int rows = e.tab == 0 ? 1 : e.tab == 1 ? static_cast<int>(e.autojoin.size()) : static_cast<int>(e.commands.size());
    e.selected = std::clamp(e.selected, 0, std::max(rows - 1, 0));
}

inline void open_editor(Model& m, std::size_t i) {
    m.editing = i;
    m.netedit = {};
    m.field = Field::none;
    refresh_editor(m);
}

/// Start editing a cell of the editor's list (Add and Edit do this).
inline void edit_cell(Model& m, int row, int col) {
    NetworkEditState& e = m.netedit;
    const core::NetworkConfig& n = m.networks[*m.editing];
    e.selected = row;
    e.edit_row = row;
    e.edit_col = col;
    if (e.tab == 0) e.edit_text = server_label(n);
    else if (e.tab == 1) e.edit_text = row < static_cast<int>(e.autojoin.size()) ? e.autojoin[static_cast<std::size_t>(row)][static_cast<std::size_t>(col)] : "";
    else e.edit_text = row < static_cast<int>(n.commands.size()) ? n.commands[static_cast<std::size_t>(row)] : "";
    m.field = Field::ne_cell;
    m.field_anchor = e.edit_text.empty() ? -1 : 0;   // the whole cell, ready to be typed over
    m.field_caret = -1;
}

/// Enter in a cell: write it back.
inline void commit_cell(Model& m) {
    NetworkEditState& e = m.netedit;
    if (!m.editing || e.edit_row < 0) return;
    core::NetworkConfig& n = m.networks[*m.editing];
    const auto row = static_cast<std::size_t>(e.edit_row);
    if (e.tab == 0) parse_server(n, e.edit_text);
    else if (e.tab == 1 && row < n.autojoin.size()) {
        auto cells = e.autojoin[row];
        cells[static_cast<std::size_t>(e.edit_col)] = e.edit_text;
        n.autojoin[row] = cells[1].empty() ? cells[0] : cells[0] + " " + cells[1];
    } else if (e.tab == 2 && row < n.commands.size()) {
        n.commands[row] = e.edit_text;
    }
    // an emptied row goes away
    if (e.tab == 1 && row < n.autojoin.size() && n.autojoin[row].empty()) n.autojoin.erase(n.autojoin.begin() + static_cast<std::ptrdiff_t>(row));
    if (e.tab == 2 && row < n.commands.size() && n.commands[row].empty()) n.commands.erase(n.commands.begin() + static_cast<std::ptrdiff_t>(row));
    m.field = Field::none;
}

// ── typing into whichever field has the caret ───────────────────────────

/// The Preferences entry with the caret: its saved value, created from the
/// default the first time it's edited.
[[nodiscard]] inline std::string* pref_slot(Model& m) {
    PrefsState& p = m.tools.prefs;
    const std::vector<ui::Setting> rows = ui::pref_rows(p.page, p.values);
    if (p.edit.row < 0 || p.edit.row >= static_cast<int>(rows.size())) return nullptr;
    const ui::Setting& r = rows[static_cast<std::size_t>(p.edit.row)];
    const std::string key = ui::pref_key(p.page, r.label);
    for (auto& [k, v] : p.values) if (k == key) return &v;
    p.values.emplace_back(key, r.value);
    return &p.values.back().second;
}
[[nodiscard]] inline std::string pref_text(const Model& m) {
    const PrefsState& p = m.tools.prefs;
    const std::vector<ui::Setting> rows = ui::pref_rows(p.page, p.values);
    if (p.edit.row < 0 || p.edit.row >= static_cast<int>(rows.size())) return {};
    return rows[static_cast<std::size_t>(p.edit.row)].value;
}
/// Stay online's entry with the caret.
[[nodiscard]] inline std::string* bnc_slot(Model& m) {
    ui::StayOnline& v = m.tools.bnc.v;
    switch (m.tools.bnc.row) {
        case 0: return &v.host;
        case 1: return &v.user;
        case 2: return &v.password;
        case 3: return &v.other_host;
        case 4: return &v.other_name;
        case 5: return &v.account;
        case 6: return &v.ppass;
        default: return nullptr;
    }
}

/// The text a field edits (nullptr: nothing has the caret).
[[nodiscard]] inline std::string* text_of(Model& m, Field f) {
    core::NetworkConfig* n = m.editing && *m.editing < m.networks.size() ? &m.networks[*m.editing] : nullptr;
    // editing a network's own identity turns "use global" off implicitly
    const auto own = [&]() -> core::NetworkConfig* {
        if (n == nullptr) return nullptr;
        if (n->use_global_identity) {
            n->use_global_identity = false;
            n->nick = m.user.nick1;
            n->nick2 = m.user.nick2;
            n->realname = m.user.realname;
            n->user = m.user.user;
        }
        return n;
    };
    switch (f) {
        case Field::nick1:  return &m.user.nick1;
        case Field::nick2:  return &m.user.nick2;
        case Field::nick3:  return &m.user.nick3;
        case Field::user:   return &m.user.user;
        case Field::find:   return &m.netlist.filter;
        case Field::rename: return &m.netlist.edit_text;
        case Field::ne_nick:  return own() ? &n->nick : nullptr;
        case Field::ne_nick2: return own() ? &n->nick2 : nullptr;
        case Field::ne_real:  return own() ? &n->realname : nullptr;
        case Field::ne_user:  return own() ? &n->user : nullptr;
        case Field::ne_password:
            if (n == nullptr) return nullptr;
            return m.netedit.login.starts_with("Server") ? &n->password : &n->sasl_password;
        case Field::ne_cell: return &m.netedit.edit_text;
        case Field::jump:    return &m.tools.jump.query;
        case Field::prompt:  return &m.tools.prompt.value;
        case Field::cl_find: return &m.tools.cl.find;
        case Field::pref:    return pref_slot(m);
        case Field::te_cell: return &m.tools.te.edit_text;
        case Field::el_cell: return &m.tools.el.edit_text;
        case Field::bnc:     return bnc_slot(m);
        case Field::none:    return nullptr;
    }
    return nullptr;
}

/// The text a field edits, without side effects (for reading).
[[nodiscard]] inline std::string field_text(const Model& m, Field f) {
    const core::NetworkConfig* n = m.editing && *m.editing < m.networks.size() ? &m.networks[*m.editing] : nullptr;
    const bool global = n != nullptr && n->use_global_identity;
    switch (f) {
        case Field::nick1:  return m.user.nick1;
        case Field::nick2:  return m.user.nick2;
        case Field::nick3:  return m.user.nick3;
        case Field::user:   return m.user.user;
        case Field::find:   return m.netlist.filter;
        case Field::rename: return m.netlist.edit_text;
        case Field::ne_nick:  return n == nullptr ? "" : global ? m.user.nick1 : n->nick;
        case Field::ne_nick2: return n == nullptr ? "" : global ? m.user.nick2 : n->nick2;
        case Field::ne_real:  return n == nullptr ? "" : global ? m.user.realname : n->realname;
        case Field::ne_user:  return n == nullptr ? "" : global ? m.user.user : n->user;
        case Field::ne_password:
            return n == nullptr ? "" : m.netedit.login.starts_with("Server") ? n->password : n->sasl_password;
        case Field::ne_cell: return m.netedit.edit_text;
        case Field::jump:    return m.tools.jump.query;
        case Field::prompt:  return m.tools.prompt.value;
        case Field::cl_find: return m.tools.cl.find;
        case Field::pref:    return pref_text(m);
        case Field::te_cell: return m.tools.te.edit_text;
        case Field::el_cell: return m.tools.el.edit_text;
        case Field::bnc:     { const std::string* s = bnc_slot(const_cast<Model&>(m)); return s ? *s : std::string{}; }
        case Field::none:    return {};
    }
    return {};
}

/// Give a field the caret. Moving in by Tab selects all of it, as GTK does;
/// a click puts the caret at the end.
inline void focus_field(Model& m, Field f, bool select_all) {
    m.field = f;
    m.field_caret = -1;
    m.field_anchor = select_all && !field_text(m, f).empty() ? 0 : -1;
}

/// Edit the focused field as an input box: the edit gets the field's text
/// with its caret and selection, and whatever it changes is written back.
/// `writes`: the edit may change the text (a caret move doesn't, so it
/// never turns a network's "use global identity" off).
template <class F>
bool edit_field(Model& m, bool writes, F&& f) {
    if (m.field == Field::none) return false;
    ui::InputState in;
    in.text = field_text(m, m.field);
    in.caret = m.field_caret;
    in.sel_anchor = m.field_anchor;
    std::forward<F>(f)(in);
    if (writes && in.text != field_text(m, m.field)) {
        std::string* t = text_of(m, m.field);
        if (t == nullptr) return false;
        *t = in.text;
    }
    m.field_caret = in.caret;
    m.field_anchor = in.has_selection() ? in.sel_anchor : -1;
    return true;
}

inline void type(Model& m, std::string_view s) {
    (void)edit_field(m, true, [&](ui::InputState& in) { ui::edit::insert(in, s); });
}

inline void backspace(Model& m, bool word = false) {
    (void)edit_field(m, true, [&](ui::InputState& in) { ui::edit::backspace(in, word); });
}

}  // namespace ircpp::app::networks
