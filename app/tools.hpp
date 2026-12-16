#pragma once
// app/tools.hpp — the windows the menus open, as functions of the Model
//
//   specs()    which are open, with their titles and sizes
//   view()     what each shows
//   hit()      which control a click landed on (input -> msg::ToolHit)
//   handle()   what that control does
//   key()      a window's own keys (Enter, Esc, Up/Down); typing into
//              their entries goes through the shared Field editing
//   refresh()  after every update: rebuild what they show from the client
//
// A tool never touches a socket: what it wants done goes into Out, which
// the program carries out.

#include "model.hpp"
#include "bouncer.hpp"
#include "desktop.hpp"
#include "fonts.hpp"
#include "network_windows.hpp"

#include <ircpp/irc/format.hpp>
#include <ircpp/ui/input_edit.hpp>

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <vector>

namespace ircpp::app::tools {

/// What a tool asks the program to do.
struct Out {
    core::Effects            fx;
    std::string              clipboard;
    std::vector<std::string> open_urls;
    std::string              open_folder;
    std::optional<core::SessionId> focus;
    std::string              insert;          ///< text for the input box
    bool                     save = false;    ///< write the settings file
    bool                     fullscreen_toggle = false;
    std::vector<std::size_t> connect;         ///< connect these m.networks
};

/// The controls a tool window's clicks land on.
enum Part : int { on_row, on_button, on_check, on_spin_up, on_spin_down, on_head, on_chart, on_cat, on_pref, on_alert,
                  on_browse, on_close, on_toggle, on_radio, on_pick, on_dismiss, on_preview };

// ── small helpers ───────────────────────────────────────────────────────

[[nodiscard]] inline bool is_open(const Model& m, Tool t) { return std::ranges::contains(m.tools.open, t); }

[[nodiscard]] inline std::string hhmm(core::Time t) {
    const std::time_t tt = core::Clock::to_time_t(t);
    std::tm tm{};
    localtime_r(&tt, &tm);
    char buf[32];
    std::strftime(buf, sizeof buf, "%H:%M", &tm);
    return buf;
}
[[nodiscard]] inline std::string date(core::Time t) {
    if (t == core::Time{}) return {};
    const std::time_t tt = core::Clock::to_time_t(t);
    std::tm tm{};
    localtime_r(&tt, &tm);
    char buf[48];
    std::strftime(buf, sizeof buf, "%a %b %d %H:%M:%S %Y", &tm);
    return buf;
}

[[nodiscard]] inline std::filesystem::path expand(std::string_view p) {
    std::string s{p};
    if (s.starts_with("~/")) if (const char* home = std::getenv("HOME")) s = std::string{home} + s.substr(1);
    return s;
}

/// Write lines to a file; the result, for the user.
[[nodiscard]] inline std::string write_file(std::string_view path, const std::vector<std::string>& lines) {
    const auto p = expand(path);
    std::error_code ec;
    if (p.has_parent_path()) std::filesystem::create_directories(p.parent_path(), ec);
    std::ofstream f{p, std::ios::binary | std::ios::trunc};
    if (!f) return std::format("can't write {}", p.string());
    for (const std::string& l : lines) f << l << '\n';
    return f.flush() ? std::format("saved {} lines to {}", lines.size(), p.string()) : std::format("can't write {}", p.string());
}

/// Say something in the front session (where the user is looking).
inline void say(Model& m, std::string_view text) {
    (void)m.client.input(m.client.focused(), "/echo " + std::string{text}, core::Clock::now());
}

[[nodiscard]] inline const core::Server* front_server(const Model& m) {
    const core::Session* s = m.client.session(m.client.focused());
    return s == nullptr ? nullptr : m.client.server(s->server);
}

inline void message(Model& m, std::string title, std::string text) {
    m.tools.message = {std::move(title), std::move(text)};
    if (!is_open(m, Tool::message)) m.tools.open.push_back(Tool::message);
}

// ── the rows the windows show (the view and the handlers agree on them) ──

struct FriendRow { std::string nick; core::ServerId server{}; bool online = false; std::string network, seen; };

[[nodiscard]] inline std::vector<FriendRow> friend_rows(const Model& m) {
    std::vector<FriendRow> out;
    for (const std::string& f : m.client.friends) {
        bool any = false;
        for (const core::FriendSeen& s : m.client.friends_seen) {
            if (s.nick != f) continue;
            const core::Server* srv = m.client.server(s.server);
            if (srv == nullptr) continue;
            any = true;
            out.push_back({f, s.server, s.online, srv->cfg.name, s.online ? "Now" : s.seen ? hhmm(*s.seen) : "Never"});
        }
        if (!any) out.push_back({f, {}, false, "ALL", "Never"});
    }
    return out;
}

[[nodiscard]] inline std::string mode_name(char c) {
    return c == 'b' ? "Ban" : c == 'e' ? "Exempt" : c == 'I' ? "Invite" : "Quiet";
}

[[nodiscard]] inline std::vector<const core::MaskEntry*> ban_rows(const Model& m) {
    std::vector<const core::MaskEntry*> out;
    const core::Session* s = m.client.session(m.tools.bl_session);
    if (s == nullptr) return out;
    constexpr char modes[] = {'b', 'e', 'I', 'q'};
    for (const core::MaskEntry& e : s->masks)
        for (int k = 0; k < 4; ++k)
            if (e.mode == modes[k] && m.tools.bl_modes[static_cast<std::size_t>(k)]) out.push_back(&e);
    return out;
}

[[nodiscard]] inline std::vector<std::pair<std::string, std::string>> jump_rows(const Model& m) {
    std::vector<std::pair<std::string, std::string>> out;
    for (const core::Session& s : m.client.sessions()) {
        const core::Server* srv = m.client.server(s.server);
        const std::string net = srv ? srv->cfg.name : "";
        out.push_back(s.kind == core::Kind::server ? std::pair{net, std::string{}} : std::pair{s.name, net});
    }
    return out;
}

/// The session a Jump To row names.
[[nodiscard]] inline core::SessionId jump_target(const Model& m, const std::pair<std::string, std::string>& row) {
    for (const core::Session& s : m.client.sessions()) {
        const core::Server* srv = m.client.server(s.server);
        const std::string net = srv ? srv->cfg.name : "";
        if (s.kind == core::Kind::server ? (row.second.empty() && row.first == net) : (row.first == s.name && row.second == net)) return s.id;
    }
    return {};
}

/// A Settings list: what was saved, else the starting rows.
[[nodiscard]] inline std::vector<std::vector<std::string>> list_rows(const Model& m, std::string_view which) {
    for (const auto& [name, rows] : m.tools.lists) if (name == which) return rows;
    return editlist_preset(which).rows;
}

/// What the codes of a Settings list command stand for.
struct Codes {
    std::string_view words;   ///< what was typed: the command's name is word 1
    std::string chan, net, me, nick, nicks, userhost, account;
};

/// Expand %1..%9, &1..&9, %c %e %n %s %a %h %u %t and %% in a command.
[[nodiscard]] inline std::string expand_codes(std::string_view cmd, const Codes& c) {
    std::vector<std::string_view> w;
    std::vector<std::size_t> at;
    for (std::size_t i = 0; i < c.words.size();) {
        while (i < c.words.size() && c.words[i] == ' ') ++i;
        if (i >= c.words.size()) break;
        const std::size_t e = std::min(c.words.find(' ', i), c.words.size());
        w.push_back(c.words.substr(i, e - i));
        at.push_back(i);
        i = e;
    }
    std::string out;
    for (std::size_t i = 0; i < cmd.size(); ++i) {
        const char k = cmd[i];
        if ((k != '%' && k != '&') || i + 1 >= cmd.size()) { out += k; continue; }
        const char x = cmd[i + 1];
        if (x >= '1' && x <= '9') {
            const auto n = static_cast<std::size_t>(x - '1');
            if (n < w.size()) out += k == '%' ? w[n] : c.words.substr(at[n]);
            ++i;
            continue;
        }
        if (k == '&') { out += k; continue; }
        switch (x) {
            case 'c': out += c.chan; break;
            case 'e': out += c.net; break;
            case 'n': out += c.me; break;
            case 's': out += c.nick; break;
            case 'a': out += c.nicks.empty() ? c.nick : c.nicks; break;
            case 'h': out += c.userhost; break;
            case 'u': out += c.account; break;
            case 't': out += hhmm(core::Clock::now()); break;
            case '%': out += '%'; break;
            default: out += k; out += x; break;
        }
        ++i;
    }
    return out;
}

/// The codes for the front session (and a nick, for the user list's commands).
[[nodiscard]] inline Codes codes_here(const Model& m, std::string_view words = {}, std::string_view nick = {}) {
    Codes c{.words = words};
    if (const core::Session* s = m.client.session(m.client.focused())) {
        if (s->kind != core::Kind::server) c.chan = s->name;
        if (const core::Server* srv = m.client.server(s->server)) {
            c.net = srv->cfg.name;
            c.me = srv->nick;
            for (const core::Member& mb : s->members)
                if (srv->isupport.casemap.equal(mb.nick, nick)) {
                    c.userhost = mb.host.empty() ? "" : mb.user + "@" + mb.host;
                    c.account = mb.account;
                }
        }
    }
    c.nick = nick;
    return c;
}

/// A typed /command that is one of the user's own: its expansion(s), else none.
[[nodiscard]] inline std::optional<std::vector<std::string>> user_command(const Model& m, std::string_view line) {
    if (!line.starts_with('/') || line.starts_with("//")) return std::nullopt;
    const std::string_view name = line.substr(1, line.find(' ') == std::string_view::npos ? std::string_view::npos : line.find(' ') - 1);
    std::vector<std::string> out;
    for (const auto& r : list_rows(m, "commands"))
        if (r.size() >= 2 && networks::lower(r[0]) == networks::lower(name) && !r[1].empty()) {
            std::string cmd = expand_codes(r[1], codes_here(m, line.substr(1)));
            out.push_back(cmd.starts_with('/') ? cmd : "/" + cmd);
        }
    if (out.empty()) return std::nullopt;
    return out;
}

/// Auto Replace: whole typed words swapped as the line is sent.
[[nodiscard]] inline std::string auto_replace(const Model& m, std::string line) {
    if (line.starts_with('/') && !line.starts_with("/me ") && !line.starts_with("/msg ") && !line.starts_with("/say ")) return line;
    const auto rows = list_rows(m, "replace");
    if (rows.empty()) return line;
    std::string out;
    for (std::size_t i = 0; i < line.size();) {
        const std::size_t e = std::min(line.find(' ', i), line.size());
        std::string word = line.substr(i, e - i);
        for (const auto& r : rows)
            if (r.size() >= 2 && !r[0].empty() && word == r[0]) { word = r[1]; break; }
        out += word;
        if (e < line.size()) out += ' ';
        i = e + 1;
    }
    return out;
}

// ── preferences: what the saved values change ───────────────────────────

[[nodiscard]] inline std::optional<std::string> pref(const Model& m, std::string_view page, std::string_view label) {
    const std::string key = pref_key(page, label);
    for (const auto& [k, v] : m.tools.prefs.values) if (k == key) return v;
    return std::nullopt;
}
[[nodiscard]] inline bool pref_on(const Model& m, std::string_view page, std::string_view label, bool dflt) {
    const auto v = pref(m, page, label);
    return v ? *v == "1" : dflt;
}
[[nodiscard]] inline int pref_int(const Model& m, std::string_view page, std::string_view label, int dflt) {
    const auto v = pref(m, page, label);
    int n = dflt;
    if (v) std::from_chars(v->data(), v->data() + v->size(), n);
    return n;
}


/// Lay the saved preferences over the model: the look, the client, the menus.
inline void apply_prefs(Model& m) {
    Prefs& p = m.prefs;
    // Appearance (the theme, dark mode and layout live in the model itself: live_prefs)
    p.color_nicks = pref_on(m, "Appearance", "Colored nicknames", true);
    {
        const auto pick = [&](std::string_view label, std::initializer_list<std::string_view> names) {
            const std::string v = pref(m, "Appearance", label).value_or("");
            int i = 0;
            for (std::string_view n : names) { if (n == v) return i; ++i; }
            return 0;
        };
        p.glow = pick("Glow", {"As the theme", "Off", "Soft", "Bright"});
        p.glass = pick("See-through window", {"As the theme", "Solid", "A little", "A lot"});
        // where the channels and the user list go (1 left-upper 2 left-lower 3 right-upper 4 right-lower 5 top 6 bottom)
        const int at = pick("Channels at", {"Left", "Right", "Top", "Bottom"});
        const bool users_left = pick("User list at", {"Right", "Left"}) == 1;
        p.tab_pos = at == 0 ? 1 : at == 1 ? 3 : at == 2 ? 5 : 6;
        p.ulist_pos = users_left ? (p.tab_pos == 1 ? 2 : 1) : (p.tab_pos == 3 ? 4 : 3);
        m.win.sess.chat.follow_hides = pref(m, "Chat", "Following a conversation").value_or("") == "Hides the rest";
    }
    m.client.color_nicks = p.color_nicks;
    p.stamp = pref_on(m, "Appearance", "Show timestamps", true);
    {
        const std::string f = pref(m, "Appearance", "Timestamp format").value_or("13:45");
        const std::string fmt = f == "13:45:09" ? "%H:%M:%S " : f == "1:45 PM" ? "%I:%M %p " : "%H:%M ";
        if (fmt != p.stamp_format) {
            p.stamp_format = fmt;
            app::detail::stamp_format() = fmt;
            m.synced.edit_rev = ~0ull;   // the times again
        }
    }
    p.compact = pref_on(m, "Appearance", "Compact lists", false);
    p.text_size = static_cast<float>(std::clamp(pref_int(m, "Appearance", "Text size", 13), 8, 32));
    p.chat_font = pref(m, "Appearance", "Font").value_or("");
    (void)use_chat_font(p.chat_font);
    // Chat
    p.chat_style = pref(m, "Chat", "Message layout").value_or("Modern") == "Classic" ? 0 : 1;
    m.win.menu.classic_chat = p.chat_style == 0;
    p.show_marker = pref_on(m, "Chat", "Mark where I stopped reading", true);
    p.group_gap = std::clamp(pref_int(m, "Chat", "New group after", 5), 1, 1440);
    // Typing
    const std::string shape = pref(m, "Typing", "Cursor shape").value_or("Block");
    p.caret_shape = shape == "Bar" ? 1 : shape == "Underline" ? 2 : 0;
    p.caret_blink = pref_on(m, "Typing", "Cursor blinks", true);
    if (!p.caret_blink) { m.blinking = false; m.win.sess.input.caret_on = true; }
    p.input_flush = pref(m, "Typing", "Input bar").value_or("Flush") != "Framed";
    p.input_nick = pref_on(m, "Typing", "Show my nick by the input", true);
    if (const bool on = pref_on(m, "Typing", "Check spelling as I type", true); on != m.spell_on) {
        m.spell_on = on;
        m.spell_caret = -2;
    }
    if (const std::string lang = pref(m, "Typing", "Spelling language").value_or("Automatic"); lang != m.spell_lang) {
        m.spell_lang = lang;
        m.spell->set_language(lang == "Automatic" ? std::string_view{} : std::string_view{lang});
        m.spell_caret = -2;
    }
    m.cmd_hints = pref_on(m, "Chat", "Suggest commands as I type /", true);
    m.client.send_typing = pref_on(m, "Chat", "Let others see when I'm typing", true);
    m.client.fetch_history = pref_on(m, "Chat", "Fetch what I missed", true);
    m.client.muted.clear();
    // joins, parts, nick and mode changes: folded to one quiet line (the
    // default), each shown, or hidden; an older "Show joins and parts" off hides
    const std::string meta = pref(m, "Chat", "Joins, parts and modes")
        .value_or(pref_on(m, "Chat", "Show joins and parts", true) ? "Fold" : "Hide");
    if (meta == "Hide")
        m.client.muted.insert(m.client.muted.end(), {core::Ev::join, core::Ev::part, core::Ev::part_reason, core::Ev::quit,
                                                     core::Ev::change_nick, core::Ev::chan_mode});
    m.client.quiet_meta = meta != "Show";
    m.smart_minutes = std::clamp(pref_int(m, "Chat", "Smart: talked within", 30), 1, 1440);
    m.client.smart_filter = meta == "Smart" ? m.smart_minutes : 0;
    if (const bool fold = meta == "Fold" || meta == "Smart"; fold != m.synced.fold_meta) {
        m.synced.fold_meta = fold;
        m.synced.edit_rev = ~0ull;   // lay the chat out again
    }
    m.client.scrollback = static_cast<std::size_t>(std::clamp(pref_int(m, "Chat", "Scrollback", 2000), 100, 100000));
    m.client.grab_urls = pref_on(m, "Chat", "Collect links", true);
    // Notifications
    m.notifications = pref_on(m, "Notifications", "Notify me", true);
    m.notify_when_focused = pref_on(m, "Notifications", "Even when ircpp is in front", false);
    m.client.highlight_words.clear();
    // a comma-separated entry, trimmed
    const auto words = [&](std::string_view page, std::string_view label, bool keep_spaces) {
        std::vector<std::string> v;
        if (const auto w = pref(m, page, label))
            for (auto part : std::views::split(*w, ',')) {
                std::string s{part.begin(), part.end()};
                if (keep_spaces) {
                    while (!s.empty() && s.front() == ' ') s.erase(0, 1);
                    while (!s.empty() && s.back() == ' ') s.pop_back();
                } else std::erase(s, ' ');
                if (!s.empty()) v.push_back(std::move(s));
            }
        return v;
    };
    m.client.highlight_words = words("Notifications", "Also highlight", false);
    m.client.no_highlight_from = words("Notifications", "Never highlight from", false);
    m.client.hide_containing = words("Chat", "Hide messages containing", true);
    m.client.strip_colors = !pref_on(m, "Chat", "Show colours in messages", true);
    m.sound = pref(m, "Notifications", "Play a sound").value_or("None");
    m.sound_when_focused = pref_on(m, "Notifications", "Sound even when ircpp is in front", false);
    // Typing: sending
    m.client.shortcodes = pref_on(m, "Typing", "Turn :shortcodes: into emoji", true);
    {
        const std::string s = pref(m, "Typing", "After a completed nick").value_or("Colon");
        m.nick_suffix = s == "Comma" ? ", " : s == "Space" ? " " : ": ";
        const std::string pm = pref(m, "Typing", "Pasting several lines").value_or("Ask first");
        m.paste_mode = pm == "Send each line" ? 1 : pm == "Keep as one line" ? 2 : 0;
        m.paste_max = std::clamp(pref_int(m, "Typing", "Ask when pasting more than", 3), 1, 1000);
    }
    // Automation
    m.client.away_after = std::chrono::minutes{std::clamp(pref_int(m, "Automation", "Go away after", 0), 0, 600)};
    m.client.away_message = pref(m, "Automation", "Away message").value_or("I'm away from the keyboard");
    m.client.away_reply = pref_on(m, "Automation", "Answer private messages while away", false);
    {
        const std::string k = pref(m, "Automation", "When I'm kicked").value_or("Stay out");
        m.client.rejoin_after = k == "Rejoin at once" ? 0 : k == "Rejoin after 10 s" ? 10 : k == "Rejoin after a minute" ? 60 : -1;
    }
    m.client.join_on_invite = pref_on(m, "Automation", "Join channels I'm invited to", false);
    m.client.regain_nick = pref_on(m, "Automation", "Take my nick back when it's free", true);
    m.client.answer_ctcp = pref_on(m, "Automation", "Answer CTCP requests", true);
    m.client.version_text = pref(m, "Automation", "Version reply").value_or("");
    m.client.ctcp_replies.clear();
    for (const auto& r : list_rows(m, "ctcpreply"))
        if (r.size() >= 2 && !r[0].empty() && !r[1].empty()) m.client.ctcp_replies.emplace_back(r[0], r[1]);
    // Logging
    m.logger->on = pref_on(m, "Logging", "Save conversations", true);
    m.logger->server_tabs = pref_on(m, "Logging", "Save server messages too", false);
    m.logger->set_folder(pref(m, "Logging", "Log folder").value_or(""));
    m.logger->backlog = pref_on(m, "Logging", "Show the last lines when a tab opens", true)
                            ? static_cast<std::size_t>(std::clamp(pref_int(m, "Logging", "Lines to show", 50), 0, 1000)) : 0;
    // the tabs' own notification levels
    m.client.levels.clear();
    for (const auto& r : list_rows(m, "levels"))
        if (r.size() >= 2) {
            const core::Level lv = r[1] == "all" ? core::Level::all : r[1] == "mentions" ? core::Level::mentions
                                 : r[1] == "mute" ? core::Level::mute : core::Level::usual;
            if (lv != core::Level::usual) m.client.levels.emplace_back(r[0], lv);
        }
    // the Settings lists that change things
    const auto buttons = list_rows(m, "buttons");
    m.win.ulist_buttons.clear();
    for (const auto& r : buttons) if (!r.empty() && !r[0].empty()) m.win.ulist_buttons.push_back(r[0]);
    m.win.menu.user_items.clear();
    for (const auto& r : list_rows(m, "usermenu")) if (!r.empty() && !r[0].empty()) m.win.menu.user_items.push_back(r[0]);
}

/// The settings shown in Settings that live in the model (and the font's
/// default name): label = value.
[[nodiscard]] inline std::vector<std::pair<std::string, std::string>> live_prefs(const Model& m) {
    std::vector<std::pair<std::string, std::string>> v{
        {"Theme", std::string{find_skin(m.theme).name}},
        {"Dark mode", m.dark ? "1" : "0"},
        {"Channels", m.win.menu.tree ? "Sidebar" : "Tabs"},
        {"Show user list", m.win.menu.userlist ? "1" : "0"},
        {"Show topic bar", m.win.menu.topicbar ? "1" : "0"},
    };
    if (m.prefs.chat_font.empty()) v.emplace_back("Font", default_chat_font());
    return v;
}

// ── opening and closing ─────────────────────────────────────────────────

inline void start_list(Model& m) {
    m.tools.el.rows = list_rows(m, m.tools.el_which);
    m.tools.el.selected = m.tools.el.rows.empty() ? -1 : 0;
    m.tools.el.edit_col = -1;
}

/// Open a tool (bring it up to date if it's open already).
inline void open(Model& m, Tool t, Out& o) {
    ToolsState& ts = m.tools;
    const core::Session* here = m.client.session(m.client.focused());
    switch (t) {
        case Tool::raw_log:
        case Tool::channel_list:
            if (here != nullptr) (t == Tool::raw_log ? ts.raw_server : ts.cl_server) = here->server;
            if (t == Tool::raw_log) ts.raw_scroll.offset.y = 1e9f;
            // a list from before is still good; none yet: ask for one
            if (t == Tool::channel_list)
                if (const core::Server* srv = m.client.server(ts.cl_server); srv && srv->online() && srv->listing.empty() && !srv->listing_open)
                    for (auto& e : m.client.request_listing(ts.cl_server)) o.fx.push_back(std::move(e));
            break;
        case Tool::ban_list:
            if (here == nullptr || here->kind != core::Kind::channel) {
                message(m, "Ban List - ircpp", "The Ban List shows a channel's bans: open it from a channel.");
                return;
            }
            ts.bl_session = here->id;
            ts.bl_sel.clear();
            for (int k = 0; k < 4; ++k)
                if (ts.bl_modes[static_cast<std::size_t>(k)]) {
                    constexpr char modes[] = {'b', 'e', 'I', 'q'};
                    for (auto& e : m.client.request_masks(here->id, modes[k])) o.fx.push_back(std::move(e));
                }
            break;
        case Tool::jump_to:
            ts.jump = {};
            ts.jump.rows = jump_rows(m);
            networks::focus_field(m, Field::jump, false);
            break;
        case Tool::text_events:
            ts.te.events = m.client.formats();
            ts.te.edit = -1;
            break;
        case Tool::edit_list: start_list(m); break;
        case Tool::preferences: ts.prefs.edit.row = -1; ts.prefs.open = -1; break;
        case Tool::about: ts.about_page = 0; break;
        case Tool::bouncer:
            bnc::stop(ts.bnc);
            ts.bnc.v.step = 0;
            ts.bnc.v.busy = false;
            ts.bnc.row = -1;
            if (m.field == Field::bnc) networks::focus_field(m, Field::none, false);
            break;
        default: break;
    }
    if (!is_open(m, t)) ts.open.push_back(t);
}

inline void close(Model& m, Tool t) {
    std::erase(m.tools.open, t);
    const auto mine = [&](Field f) {
        switch (f) {
            case Field::jump: return t == Tool::jump_to;
            case Field::prompt: return t == Tool::prompt;
            case Field::cl_find: return t == Tool::channel_list;
            case Field::pref: return t == Tool::preferences;
            case Field::te_cell: return t == Tool::text_events;
            case Field::el_cell: return t == Tool::edit_list;
            case Field::bnc: return t == Tool::bouncer;
            default: return false;
        }
    };
    if (mine(m.field)) networks::focus_field(m, Field::none, false);
    if (t == Tool::text_events) m.tools.te.edit = -1;
    if (t == Tool::message) m.paste_lines.clear();
    if (t == Tool::edit_list) m.tools.el.edit_col = -1;
    if (t == Tool::preferences) m.tools.prefs.edit.row = -1;
    if (t == Tool::bouncer) bnc::stop(m.tools.bnc);
}

/// Open a one-line prompt.
inline void ask(Model& m, Ask a, std::string title, std::string label, std::string value = {}) {
    m.tools.prompt = {a, std::move(title), std::move(label), std::move(value), m.client.focused()};
    if (!is_open(m, Tool::prompt)) m.tools.open.push_back(Tool::prompt);
    networks::focus_field(m, Field::prompt, true);
}

// ── windows ─────────────────────────────────────────────────────────────

[[nodiscard]] inline std::string net_name(const Model& m, core::ServerId id) {
    const core::Server* s = m.client.server(id);
    return s == nullptr ? "none" : s->cfg.name;
}

[[nodiscard]] inline std::vector<WindowSpec> specs(const Model& m) {
    std::vector<WindowSpec> out;
    const auto spec = [&](Tool t, std::string title, std::string_view size_key, Vec2 size = {}, Vec2 min = {240, 160}) {
        out.push_back({.id = window_of(t), .title = std::move(title), .size = size.x > 0 ? size : window_size(size_key), .min_size = min});
    };
    for (Tool t : m.tools.open) {
        switch (t) {
            case Tool::about: spec(t, "About ircpp", "about", {}, {300, 280}); break;
            case Tool::raw_log: spec(t, std::format("Raw Log ({}) - ircpp", net_name(m, m.tools.raw_server)), "raw-log"); break;
            case Tool::url_grabber: spec(t, "Links - ircpp", "url-grabber"); break;
            case Tool::mentions: spec(t, "Mentions - ircpp", "mentions"); break;
            case Tool::channel_list:
                spec(t, std::format("Channel List ({}) - ircpp", net_name(m, m.tools.cl_server)), "channel-list", {}, {560, 360});
                break;
            case Tool::ban_list: {
                const core::Session* s = m.client.session(m.tools.bl_session);
                spec(t, std::format("Ban List ({}) - ircpp", s ? s->name : "?"), "ban-list", {}, {480, 220});
                break;
            }
            case Tool::friends: spec(t, "Friends List - ircpp", "friends"); break;
            case Tool::ignore_list: spec(t, "Ignore list - ircpp", "ignore-list", {}, {560, 260}); break;
            case Tool::jump_to: spec(t, "Jump To - ircpp", "jump-to"); break;
            case Tool::char_chart: spec(t, "Character Chart - ircpp", "", {520, 390}, {520, 390}); break;
            case Tool::prompt: spec(t, m.tools.prompt.title, "", {380, 104}, {300, 104}); break;
            case Tool::preferences: spec(t, "Settings - ircpp", "preferences", {}, {620, 420}); break;
            case Tool::text_events: spec(t, "Text Events - ircpp", "text-events", {}, {480, 440}); break;
            case Tool::keys: spec(t, "Keyboard Shortcuts - ircpp", "keys", {}, {480, 300}); break;
            case Tool::edit_list: spec(t, editlist_preset(m.tools.el_which).title, "edit-list", {}, {360, 200}); break;
            case Tool::plugins: spec(t, "Plugins and Scripts - ircpp", "plugins"); break;
            case Tool::dcc_chat: spec(t, "DCC Chat List - ircpp", "dcc-chat"); break;
            case Tool::transfers: spec(t, "Uploads and Downloads - ircpp", "file-transfers", {}, {560, 220}); break;
            case Tool::message: spec(t, m.tools.message.title, "", {380, 150}, {300, 130}); break;
            case Tool::bouncer: spec(t, "Stay Online - ircpp", "", {540, 620}, {480, 560}); break;
            case Tool::count_: break;
        }
    }
    return out;
}

[[nodiscard]] inline Node view(const Ui& u, const Model& m, Tool t) {
    const ToolsState& ts = m.tools;
    switch (t) {
        case Tool::about: return about(u, m.tools.about_page, &m.tools.about_scroll);
        case Tool::raw_log: {
            std::vector<RawLine> lines;
            std::size_t n = 0;
            for (auto it = ts.raw.rbegin(); it != ts.raw.rend() && n < 1000; ++it)
                if (it->server == ts.raw_server) { lines.push_back({it->out, it->text}); ++n; }
            std::ranges::reverse(lines);
            return raw_log(u, lines, ts.raw_scroll);
        }
        case Tool::url_grabber: return url_grabber(u, m.client.urls, ts.url_sel, &ts.url_scroll, m.client.grab_urls);
        case Tool::mentions: {
            std::vector<ui::Mention> rows;
            for (const core::Mention& x : m.client.mention_log)
                rows.push_back({hhmm(x.at), x.where + " (" + x.network + ")", x.who, x.text});
            return mentions_window(u, rows, ts.mention_sel, &ts.mention_scroll);
        }
        case Tool::channel_list: return channel_list(u, ts.cl);
        case Tool::ban_list: {
            std::vector<std::vector<std::string>> rows;
            for (const core::MaskEntry* e : ban_rows(m)) rows.push_back({mode_name(e->mode), e->mask, e->by, date(e->at)});
            const core::Session* s = m.client.session(ts.bl_session);
            const core::Server* srv = s ? m.client.server(s->server) : nullptr;
            bool op = false;
            if (s && srv)
                for (const core::Member& mb : s->members)
                    if (srv->isupport.casemap.equal(mb.nick, srv->nick)) op = mb.top() == '@' || mb.top() == '~' || mb.top() == '&' || mb.top() == '%';
            return ban_list(u, rows, ts.bl_sel, ts.bl_modes, op && srv && srv->online(), &ts.bl_scroll);
        }
        case Tool::friends: {
            FriendsState fs;
            for (const FriendRow& f : friend_rows(m)) fs.friends.push_back({f.nick, f.network, f.online, f.seen});
            fs.selected = ts.fr_sel;
            return friends_list(u, fs);
        }
        case Tool::ignore_list: {
            std::vector<IgnoreEntry> rows;
            for (const core::Ignore& i : m.client.ignores)
                rows.push_back({i.mask, (i.what & core::Ignore::channel) != 0, (i.what & core::Ignore::priv) != 0,
                                (i.what & core::Ignore::notice) != 0, (i.what & core::Ignore::ctcp) != 0,
                                (i.what & core::Ignore::dcc) != 0, (i.what & core::Ignore::invite) != 0,
                                (i.what & core::Ignore::unignore) != 0});
            const core::IgnoreCounts& c = m.client.ignored;
            return ignore_list(u, rows, ts.ig_sel, {c.channel, c.priv, c.notice, c.ctcp, c.invite});
        }
        case Tool::jump_to: {
            JumpToState j = ts.jump;
            j.caret = m.field == Field::jump ? m.field_caret : -1;
            j.anchor = m.field == Field::jump ? m.field_anchor : -1;
            j.xs = &ts.jump_xs;
            return jump_to(u, j);
        }
        case Tool::char_chart: return char_chart(u);
        case Tool::prompt: {
            EntryOpts o{.focused = m.field == Field::prompt, .xs = &ts.prompt_xs};
            if (o.focused) {
                o.caret = m.field_caret;
                if (m.field_anchor >= 0) { o.sel_from = m.field_anchor; o.sel_to = m.field_caret < 0 ? static_cast<int>(ts.prompt.value.size()) : m.field_caret; }
            }
            return get_str_dialog(u, "gs", ts.prompt.label, ts.prompt.value, o);
        }
        case Tool::preferences: return preferences(u, ts.prefs, m.win.menu.mac);
        case Tool::text_events: return text_events(u, ts.te);
        case Tool::keys: return keyboard_shortcuts(u, ts.keys);
        case Tool::edit_list: return edit_list(u, editlist_preset(ts.el_which), ts.el);
        case Tool::plugins: return plugins_window(u, {}, -1);
        case Tool::dcc_chat: return dcc_chat_list(u, {}, {});
        case Tool::transfers: return file_transfers(u, {}, -1);
        case Tool::message:
            if (!m.paste_lines.empty())
                return message_dialog(u, "msg", ts.message.text, {{"_Cancel"}, {"As _One Line"}, {std::format("_Send {} Lines", m.paste_lines.size()), true}});
            return message_dialog(u, "msg", ts.message.text, {{"_OK", true}});
        case Tool::bouncer: {
            const BouncerSetup& b = ts.bnc;
            const std::string* values[] = {&b.v.host, &b.v.user, &b.v.password, &b.v.other_host, &b.v.other_name, &b.v.account, &b.v.ppass};
            std::array<EntryOpts, 7> e{};
            for (std::size_t r = 0; r < 7; ++r) {
                e[r].xs = &ts.bnc_xs[r];
                if (m.field == Field::bnc && b.row == static_cast<int>(r)) {
                    e[r].focused = true;
                    e[r].caret = m.field_caret;
                    if (m.field_anchor >= 0) {
                        e[r].sel_from = m.field_anchor;
                        e[r].sel_to = m.field_caret < 0 ? static_cast<int>(values[r]->size()) : m.field_caret;
                    }
                }
            }
            return stay_online(u, b.v, e);
        }
        case Tool::count_: break;
    }
    return about(u);
}

// ── where a click landed ────────────────────────────────────────────────

[[nodiscard]] inline int which(std::uint64_t node, std::string_view id, int n) {
    for (int i = 0; i < n; ++i)
        if (node == node_id(id, static_cast<std::size_t>(i))) return i;
    return -1;
}

[[nodiscard]] inline std::optional<msg::ToolHit> hit(const Model& m, std::uint64_t node, int count) {
    const ToolsState& ts = m.tools;
    const auto rows_of = [&](Tool t) -> int {
        switch (t) {
            case Tool::url_grabber: return static_cast<int>(m.client.urls.size());
            case Tool::mentions: return static_cast<int>(m.client.mention_log.size());
            case Tool::channel_list: return static_cast<int>(ts.cl.channels.size());
            case Tool::ban_list: return static_cast<int>(ban_rows(m).size());
            case Tool::friends: return static_cast<int>(friend_rows(m).size());
            case Tool::ignore_list: return static_cast<int>(m.client.ignores.size());
            case Tool::jump_to: return static_cast<int>(jump_matches(ts.jump).size());
            case Tool::text_events: return static_cast<int>(ts.te.events.size());
            case Tool::keys: return static_cast<int>(ts.keys.keys.size());
            case Tool::edit_list: return static_cast<int>(ts.el.rows.size());
            default: return 0;
        }
    };
    const auto h = [&](Tool t, int part, int i) { return msg::ToolHit{t, part, i, count}; };
    for (Tool t : ts.open) {
        const auto list = [&](std::string_view id) { return which(node, id, rows_of(t)); };
        const auto btn = [&](std::string_view id, int n) { return which(node, id, n); };
        int i = -1;
        switch (t) {
            case Tool::about:
                if ((i = btn("about-btn", 3)) >= 0) return h(t, on_button, i);
                if ((i = btn("about-tab", 3)) >= 0) return h(t, on_cat, i);
                if (node == node_id("about-link")) return h(t, on_button, 3);
                break;
            case Tool::bouncer: {
                // Stay online: its parts (see ui::stay_online)
                const ui::StayOnline& v = ts.bnc.v;
                if ((i = btn("so-btn", 3)) >= 0) return h(t, on_button, i);
                if ((i = btn("so-choice", 3)) >= 0) return h(t, on_cat, i);
                if (node == node_id("so-trust")) return h(t, on_toggle, 0);
                if ((i = btn("so-net", static_cast<int>(v.nets.size()))) >= 0) return h(t, on_check, i);
                if ((i = btn("so-pnet", static_cast<int>(v.pnets.size()))) >= 0) return h(t, on_row, i);
                if ((i = btn("so-link", 3)) >= 0) return h(t, on_head, i);
                if ((i = btn("so-mine-c", static_cast<int>(v.mine.size()))) >= 0) return h(t, on_spin_up, i);
                if ((i = btn("so-mine-f", static_cast<int>(v.mine.size()))) >= 0) return h(t, on_spin_down, i);
                break;
            }
            case Tool::raw_log: if ((i = btn("raw-btn", 2)) >= 0) return h(t, on_button, i); break;
            case Tool::url_grabber:
                if ((i = list("ug-list")) >= 0) return h(t, on_row, i);
                if ((i = btn("ug-btn", 3)) >= 0) return h(t, on_button, i);
                break;
            case Tool::mentions:
                if ((i = list("mn-list")) >= 0) return h(t, on_row, i);
                if ((i = btn("mn-btn", 1)) >= 0) return h(t, on_button, i);
                break;
            case Tool::channel_list:
                if ((i = list("cl-list")) >= 0) return h(t, on_row, i);
                if ((i = btn("cl-head", 3)) >= 0) return h(t, on_head, i);
                if ((i = btn("cl-btn", 3)) >= 0) return h(t, on_button, i);
                if ((i = btn("cl-look", 2)) >= 0) return h(t, on_check, i);
                if (node == spin_arrow("cl-min", true)) return h(t, on_spin_up, 0);
                if (node == spin_arrow("cl-min", false)) return h(t, on_spin_down, 0);
                if (node == spin_arrow("cl-max", true)) return h(t, on_spin_up, 1);
                if (node == spin_arrow("cl-max", false)) return h(t, on_spin_down, 1);
                break;
            case Tool::ban_list:
                if ((i = list("bl-list")) >= 0) return h(t, on_row, i);
                if ((i = btn("bl-mode", 4)) >= 0) return h(t, on_check, i);
                if ((i = btn("bl-btn", 4)) >= 0) return h(t, on_button, i);
                break;
            case Tool::friends:
                if ((i = list("fr-list")) >= 0) return h(t, on_row, i);
                if ((i = btn("fr-btn", 3)) >= 0) return h(t, on_button, i);
                break;
            case Tool::ignore_list:
                if ((i = btn("ig-list-tog", static_cast<int>(m.client.ignores.size()) * 16)) >= 0) return h(t, on_toggle, i);
                if ((i = list("ig-list")) >= 0) return h(t, on_row, i);
                if ((i = btn("ig-btn", 3)) >= 0) return h(t, on_button, i);
                break;
            case Tool::jump_to: if ((i = list("jt-list")) >= 0) return h(t, on_row, i); break;
            case Tool::char_chart: if ((i = btn("chart", 14 * 32)) >= 0) return h(t, on_chart, i); break;
            case Tool::prompt: if ((i = btn("gs", 2)) >= 0) return h(t, on_button, i); break;
            case Tool::preferences: {
                const auto prow = pref_rows(ts.prefs);
                const int rows = static_cast<int>(prow.size());
                if (ts.prefs.open >= 0 && ts.prefs.open < rows) {
                    const int n = static_cast<int>(pref_choices(prow[static_cast<std::size_t>(ts.prefs.open)].label, ts.prefs.fonts).size());
                    if ((i = btn("pref-dd", n)) >= 0) return h(t, on_pick, i);
                    if (node != node_id("pref-dd-area")) return h(t, on_dismiss, 0);   // anywhere else closes it
                    break;
                }
                if ((i = btn("pref-cat", 13)) >= 0) return h(t, on_cat, i);
                if (node == node_id("pref-close")) return h(t, on_close, 0);
                for (int r = 0; r < rows; ++r) {
                    if (node == spin_arrow("pref", true, static_cast<std::size_t>(r))) return h(t, on_spin_up, r);
                    if (node == spin_arrow("pref", false, static_cast<std::size_t>(r))) return h(t, on_spin_down, r);
                }
                if ((i = btn("pref", rows)) >= 0) return h(t, on_pref, i);
                break;
            }
            case Tool::text_events:
                if ((i = list("te-list")) >= 0) return h(t, on_row, i);
                if ((i = btn("te-btn", 4)) >= 0) return h(t, on_button, i);
                break;
            case Tool::keys:
                if ((i = list("ks-list")) >= 0) return h(t, on_row, i);
                if ((i = btn("ks-btn", 4)) >= 0) return h(t, on_button, i);
                break;
            case Tool::edit_list:
                if ((i = list("el-list")) >= 0) return h(t, on_row, i);
                if ((i = btn("el-btn", 4)) >= 0) return h(t, on_button, i);
                break;
            case Tool::plugins: if ((i = btn("pl-btn", 3)) >= 0) return h(t, on_button, i); break;
            case Tool::dcc_chat: if ((i = btn("dc-btn", 2)) >= 0) return h(t, on_button, i); break;
            case Tool::transfers:
                if ((i = btn("dcc-btn", 5)) >= 0) return h(t, on_button, i);
                if ((i = btn("dcc-show", 3)) >= 0) return h(t, on_radio, i);
                break;
            case Tool::message: if ((i = btn("msg", 3)) >= 0) return h(t, on_button, i); break;
            case Tool::count_: break;
        }
    }
    return std::nullopt;
}

/// The entry a node is, in an open tool window (second: the Preferences row).
[[nodiscard]] inline std::optional<std::pair<Field, int>> field_at(const Model& m, std::uint64_t node) {
    for (Tool t : m.tools.open) {
        switch (t) {
            case Tool::jump_to: if (node == node_id("jt-entry")) return std::pair{Field::jump, -1}; break;
            case Tool::prompt: if (node == node_id("gs", 100)) return std::pair{Field::prompt, -1}; break;
            case Tool::channel_list: if (node == node_id("cl-find")) return std::pair{Field::cl_find, -1}; break;
            case Tool::text_events: if (node == node_id("te-list-edit")) return std::pair{Field::te_cell, -1}; break;
            case Tool::edit_list: if (node == node_id("el-list-edit")) return std::pair{Field::el_cell, -1}; break;
            case Tool::bouncer:
                for (int r = 0; r < 7; ++r)
                    if (node == node_id("bnc-entry", static_cast<std::size_t>(r))) return std::pair{Field::bnc, r};
                break;
            case Tool::preferences: {
                const auto rows = pref_rows(m.tools.prefs);
                for (std::size_t r = 0; r < rows.size(); ++r)
                    if ((rows[r].kind == Setting::entry_ || rows[r].kind == Setting::file) && rows[r].sensitive && node == node_id("pref", r))
                        return std::pair{Field::pref, static_cast<int>(r)};
                break;
            }
            default: break;
        }
    }
    return std::nullopt;
}

[[nodiscard]] inline const std::vector<float>* xs_of(const Model& m, Field f) {
    switch (f) {
        case Field::jump: return &m.tools.jump_xs;
        case Field::prompt: return &m.tools.prompt_xs;
        case Field::cl_find: return &m.tools.cl_xs;
        case Field::pref: return &m.tools.pref_xs;
        case Field::te_cell: return &m.tools.te_xs;
        case Field::el_cell: return &m.tools.el_xs;
        case Field::bnc: return m.tools.bnc.row >= 0 && m.tools.bnc.row < 7 ? &m.tools.bnc_xs[static_cast<std::size_t>(m.tools.bnc.row)] : nullptr;
        default: return nullptr;
    }
}

/// Which tool a field's entry is in.
[[nodiscard]] inline std::optional<Tool> tool_of_field(Field f) {
    switch (f) {
        case Field::jump: return Tool::jump_to;
        case Field::prompt: return Tool::prompt;
        case Field::cl_find: return Tool::channel_list;
        case Field::pref: return Tool::preferences;
        case Field::te_cell: return Tool::text_events;
        case Field::el_cell: return Tool::edit_list;
        case Field::bnc: return Tool::bouncer;
        default: return std::nullopt;
    }
}

/// The scrolled lists with state of their own: scrollbar id, scrolled area id.
struct ScrolledList { std::string_view bar, area; ScrollState* (*state)(Model&); };
inline constexpr ScrolledList scrolled_lists[] = {
    {"ug-list-sb", "ug-list-area", [](Model& m) { return &m.tools.url_scroll; }},
    {"mn-list-sb", "mn-list-area", [](Model& m) { return &m.tools.mention_scroll; }},
    {"cl-list-sb", "cl-list-area", [](Model& m) { return &m.tools.cl.scroll; }},
    {"bl-list-sb", "bl-list-area", [](Model& m) { return &m.tools.bl_scroll; }},
    {"te-list-sb", "te-list-area", [](Model& m) { return &m.tools.te.scroll; }},
    {"ks-list-sb", "ks-list-area", [](Model& m) { return &m.tools.keys.scroll; }},
    {"el-list-sb", "el-list-area", [](Model& m) { return &m.tools.el.scroll; }},
    {"raw-sb", "raw", [](Model& m) { return &m.tools.raw_scroll; }},
    {"pref-sb", "pref-area", [](Model& m) { return &m.tools.prefs.scroll; }},
    {"snd-list-sb", "snd-list-area", [](Model& m) { return &m.tools.prefs.sounds.scroll; }},
    {"nl-net-sb", "nl-net-area", [](Model& m) { return &m.netlist.scroll; }},
    {"cmd-sb", "cmd-area", [](Model& m) { return &m.win.sess.cmd.scroll; }},
    {"about-sb", "about-area", [](Model& m) { return &m.tools.about_scroll; }},
};

/// The scrolled lists' scrollbars: which list a node is a part of.
[[nodiscard]] inline std::optional<std::pair<ScrollPart, std::uint64_t>> bar_at(const Model& m, std::uint64_t node) {
    if (m.tools.open.empty() && !m.netlist_open && !m.editing) return std::nullopt;
    for (const ScrolledList& l : scrolled_lists)
        if (const auto part = scroll_part(node, l.bar)) return std::pair{*part, node_id(l.bar)};
    for (const auto& [id, st] : m.scrolls)
        if (const auto part = scroll_part(node, id + "-sb")) return std::pair{*part, node_id(id + "-sb")};
    return std::nullopt;
}

/// A list's scroll state by its scrollbar's id.
[[nodiscard]] inline ScrollState* scroll_of(Model& m, std::uint64_t bar) {
    for (const ScrolledList& l : scrolled_lists)
        if (bar == node_id(l.bar)) return l.state(m);
    for (auto& [id, st] : m.scrolls)
        if (bar == node_id(id + "-sb")) return &st;
    return nullptr;
}

/// A list's scroll state by the id of its scrolled area (where the wheel lands).
[[nodiscard]] inline ScrollState* wheel_of(Model& m, std::uint64_t area) {
    for (const ScrolledList& l : scrolled_lists)
        if (area == node_id(l.area)) return l.state(m);
    for (auto& [id, st] : m.scrolls)
        if (area == node_id(id + "-area")) return &st;
    return nullptr;
}
[[nodiscard]] inline bool is_wheel_area(const Model& m, std::uint64_t area) {
    for (const ScrolledList& l : scrolled_lists)
        if (area == node_id(l.area)) return true;
    for (const auto& kv : m.scrolls)
        if (area == node_id(kv.first + "-area")) return true;
    return false;
}

// ── keeping them up to date ─────────────────────────────────────────────

/// The Channel List's rows: the server's listing, filtered and sorted.
inline void refresh_channel_list(Model& m) {
    ToolsState& ts = m.tools;
    ChannelListState& cl = ts.cl;
    const core::Server* srv = m.client.server(ts.cl_server);
    cl.can_download = srv != nullptr && srv->online();
    cl.downloading = srv != nullptr && srv->listing_open;
    cl.find_focused = m.field == Field::cl_find;
    cl.caret = cl.find_focused ? m.field_caret : -1;
    cl.anchor = cl.find_focused ? m.field_anchor : -1;
    cl.xs = &ts.cl_xs;
    const std::string key = std::format("{}/{}/{}/{}/{}/{}/{}/{}/{}", static_cast<unsigned>(ts.cl_server), srv ? srv->listing_rev : 0,
                                        cl.find, cl.min_users, cl.max_users, cl.in_name, cl.in_topic, cl.sort_column, cl.ascending);
    if (key == ts.cl_built) return;
    ts.cl_built = key;
    cl.channels.clear();
    ts.cl_rows.clear();
    cl.users_total = 0;
    cl.channels_total = 0;
    if (srv == nullptr) return;
    int lo = 0, hi = 1 << 30;
    std::from_chars(cl.min_users.data(), cl.min_users.data() + cl.min_users.size(), lo);
    std::from_chars(cl.max_users.data(), cl.max_users.data() + cl.max_users.size(), hi);
    const std::string want = networks::lower(cl.find);
    for (std::size_t i = 0; i < srv->listing.size(); ++i) {
        const core::Listing& l = srv->listing[i];
        cl.users_total += l.users;
        ++cl.channels_total;
        if (l.users < lo || l.users > hi) continue;
        if (!want.empty()) {
            const bool in_name = cl.in_name && networks::lower(l.name).contains(want);
            const bool in_topic = cl.in_topic && networks::lower(irc::strip_irc(l.topic)).contains(want);
            if (!in_name && !in_topic) continue;
        }
        ts.cl_rows.push_back(static_cast<int>(i));
    }
    std::ranges::stable_sort(ts.cl_rows, [&](int a, int b) {
        const core::Listing& x = srv->listing[static_cast<std::size_t>(a)];
        const core::Listing& y = srv->listing[static_cast<std::size_t>(b)];
        const bool less = cl.sort_column == 1 ? x.users < y.users
                        : cl.sort_column == 2 ? networks::lower(x.topic) < networks::lower(y.topic)
                                              : networks::lower(x.name) < networks::lower(y.name);
        const bool more = cl.sort_column == 1 ? y.users < x.users
                        : cl.sort_column == 2 ? networks::lower(y.topic) < networks::lower(x.topic)
                                              : networks::lower(y.name) < networks::lower(x.name);
        return cl.ascending ? less : more;
    });
    for (int r : ts.cl_rows) {
        const core::Listing& l = srv->listing[static_cast<std::size_t>(r)];
        cl.channels.push_back({l.name, std::to_string(l.users), irc::strip_irc(l.topic)});
    }
    cl.selected = std::min(cl.selected, static_cast<int>(cl.channels.size()) - 1);
}

/// After every update.
inline void refresh(Model& m) {
    ToolsState& ts = m.tools;
    if (ts.open.empty()) return;
    if (is_open(m, Tool::channel_list)) refresh_channel_list(m);
    if (is_open(m, Tool::jump_to)) ts.jump.rows = jump_rows(m);
    if (is_open(m, Tool::bouncer)) bnc::refresh(m);
    if (is_open(m, Tool::preferences)) {
        ts.prefs.live = live_prefs(m);
        if (ts.prefs.fonts.empty()) ts.prefs.fonts = chat_font_families();
    }
    // the in-place entries' carets
    ts.prefs.edit.caret = m.field == Field::pref ? m.field_caret : -1;
    ts.prefs.edit.anchor = m.field == Field::pref ? m.field_anchor : -1;
    ts.prefs.edit.xs = &ts.pref_xs;
    if (m.field != Field::pref) ts.prefs.edit.row = -1;
    ts.te.edit_caret = m.field == Field::te_cell ? m.field_caret : -1;
    ts.te.edit_anchor = m.field == Field::te_cell ? m.field_anchor : -1;
    ts.te.edit_xs = &ts.te_xs;
    if (m.field != Field::te_cell) ts.te.edit = -1;
    ts.el.edit_caret = m.field == Field::el_cell ? m.field_caret : -1;
    ts.el.edit_anchor = m.field == Field::el_cell ? m.field_anchor : -1;
    ts.el.edit_xs = &ts.el_xs;
    if (m.field != Field::el_cell) ts.el.edit_col = -1;
    const auto clamp_sel = [](int& sel, std::size_t n) { if (sel >= static_cast<int>(n)) sel = static_cast<int>(n) - 1; };
    clamp_sel(ts.url_sel, m.client.urls.size());
    clamp_sel(ts.mention_sel, m.client.mention_log.size());
    clamp_sel(ts.ig_sel, m.client.ignores.size());
    clamp_sel(ts.fr_sel, friend_rows(m).size());
    if (m.client.session(ts.bl_session) == nullptr && is_open(m, Tool::ban_list)) close(m, Tool::ban_list);
}

/// Every line in and out, for the Raw Log.
inline void record_raw(Model& m, core::ServerId server, bool out, std::string_view line) {
    ToolsState& ts = m.tools;
    ts.raw.push_back({server, out, std::string{line}});
    if (ts.raw.size() > 4000) ts.raw.pop_front();
}

// ── what the controls do ────────────────────────────────────────────────

/// The selected rows of a Settings list (or Text Events) take their edit.
inline void commit_cell(Model& m) {
    ToolsState& ts = m.tools;
    if (m.field == Field::te_cell && ts.te.edit >= 0 && ts.te.selected >= 0 &&
        ts.te.selected < static_cast<int>(ts.te.events.size())) {
        auto& formats = m.client.formats();
        const auto i = static_cast<std::size_t>(ts.te.selected);
        ts.te.events[i].format = ts.te.edit_text;
        if (i < formats.size()) formats[i].format = ts.te.edit_text;
        ts.te.preview.lines.push_back({"", format_event(ts.te.edit_text, sample_args(ts.te.events[i]))});
        ts.te.edit = -1;
        networks::focus_field(m, Field::none, false);
        networks::save(m);
    }
    if (m.field == Field::el_cell && ts.el.edit_col >= 0 && ts.el.selected >= 0 &&
        ts.el.selected < static_cast<int>(ts.el.rows.size())) {
        auto& r = ts.el.rows[static_cast<std::size_t>(ts.el.selected)];
        if (r.size() < 2) r.resize(2);
        r[static_cast<std::size_t>(ts.el.edit_col)] = ts.el.edit_text;
        ts.el.edit_col = -1;
        networks::focus_field(m, Field::none, false);
    }
}

inline void edit_cell(Model& m, int col) {
    ToolsState& ts = m.tools;
    if (ts.el.selected < 0 || ts.el.selected >= static_cast<int>(ts.el.rows.size())) return;
    auto& r = ts.el.rows[static_cast<std::size_t>(ts.el.selected)];
    if (r.size() < 2) r.resize(2);
    ts.el.edit_col = col;
    ts.el.edit_text = r[static_cast<std::size_t>(col)];
    networks::focus_field(m, Field::el_cell, true);
    ts.el.edit_col = col;
}

/// A Preferences value changed: save it, apply it.
inline void set_pref(Model& m, const Setting& r, std::string v, Out& o) {
    o.save = true;
    // the ones that live in the model
    if (r.label == "Theme") {
        for (const Skin& s : skins()) if (s.name == v) m.theme = std::string{s.id};
        return;
    }
    if (r.label == "Dark mode") { m.dark = v == "1"; return; }
    if (r.label == "Channels") { m.win.menu.tree = v == "Sidebar"; return; }
    if (r.label == "Show user list") { m.win.menu.userlist = v == "1"; return; }
    if (r.label == "Show topic bar") { m.win.menu.topicbar = v == "1"; return; }
    const std::string key = pref_key(m.tools.prefs.page, r.label);
    auto& vals = m.tools.prefs.values;
    const auto it = std::ranges::find(vals, key, &std::pair<std::string, std::string>::first);
    if (it != vals.end()) it->second = std::move(v);
    else vals.emplace_back(key, std::move(v));
    apply_prefs(m);
}

/// A setting by page and label, from anywhere (a menu, a shortcut).
inline void set_pref_value(Model& m, std::string_view page, std::string_view label, std::string v, Out& o) {
    o.save = true;
    const std::string key = pref_key(page, label);
    auto& vals = m.tools.prefs.values;
    const auto it = std::ranges::find(vals, key, &std::pair<std::string, std::string>::first);
    if (it != vals.end()) it->second = std::move(v);
    else vals.emplace_back(key, std::move(v));
    apply_prefs(m);
}

inline void step_spin(std::string& value, int dir, int lo = 0, int hi = 1 << 30) {
    int n = 0;
    std::from_chars(value.data(), value.data() + value.size(), n);
    value = std::to_string(std::clamp(n + dir, lo, hi));
}

/// The Settings lists a button opens, by the button's row.
[[nodiscard]] inline std::string_view pref_list(std::string_view label) {
    if (label == "Your commands") return "commands";
    if (label == "Replace as you type") return "replace";
    if (label == "Your menu") return "usermenu";
    if (label == "User list buttons") return "buttons";
    if (label == "CTCP answers") return "ctcpreply";
    return {};
}

/// A Settings button: open its list, or its folder.
inline void pref_button(Model& m, std::string_view label) {
    if (label == "Open the log folder") {
        std::error_code ec;
        std::filesystem::create_directories(m.logger->folder(), ec);
        (void)desktop::open_folder(m.logger->folder().string());
        return;
    }
    if (const std::string_view which = pref_list(label); !which.empty()) {
        m.tools.el_which = std::string{which};
        start_list(m);
        if (!is_open(m, Tool::edit_list)) m.tools.open.push_back(Tool::edit_list);
    }
}

inline void focus_session(Model& m, core::SessionId id, Out& o) {
    if (id != core::SessionId{}) o.focus = id;
    (void)m;
}

/// Run a command as if typed in a server's tab (or the front session).
inline void run(Model& m, core::ServerId server, std::string_view line, Out& o) {
    core::SessionId where = m.client.focused();
    if (const core::Server* s = m.client.server(server)) {
        const core::Session* f = m.client.session(where);
        if (f == nullptr || f->server != server) where = s->tab;
    }
    for (auto& e : m.client.input(where, line, core::Clock::now())) o.fx.push_back(std::move(e));
}

/// The answer to "Send these lines?": 0 cancel, 1 as one line in the box, 2 send.
inline void answer_paste(Model& m, int choice, Out& o) {
    std::vector<std::string> lines = std::exchange(m.paste_lines, {});
    if (lines.empty()) return;
    if (choice == 1) {
        std::string one;
        for (const std::string& l : lines) one += (one.empty() ? "" : " ") + l;
        edit::clear(m.win.sess.input);
        edit::insert(m.win.sess.input, one);
    } else if (choice == 2) {
        for (const std::string& l : lines)
            for (auto& e : m.client.input(m.paste_to, l, core::Clock::now())) o.fx.push_back(std::move(e));
    }
}

/// The answer to the prompt.
inline void answer(Model& m, Out& o) {
    const PromptState p = m.tools.prompt;
    close(m, Tool::prompt);
    std::string v = p.value;
    const core::Session* s = m.client.session(p.session);
    const core::ServerId server = s ? s->server : core::ServerId{};
    switch (p.ask) {
        case Ask::join:
            if (v.empty() || v == "#") return;
            if (const core::Server* srv = m.client.server(server); srv && !srv->isupport.is_channel(v)) v = "#" + v;
            run(m, server, "/join " + v, o);
            break;
        case Ask::nick: if (!v.empty()) run(m, server, "/nick " + v, o); break;
        case Ask::away: run(m, server, v.empty() ? "/away" : "/away " + v, o); break;
        case Ask::topic: run(m, server, "/topic " + v, o); break;
        case Ask::add_friend:
            if (!v.empty()) for (auto& e : m.client.add_friend(v)) o.fx.push_back(std::move(e));
            o.save = true;
            break;
        case Ask::add_ignore: {
            if (v.empty()) return;
            std::string mask = v;
            if (mask.find_first_of("!@") == std::string::npos) mask += "!*@*";
            if (std::ranges::none_of(m.client.ignores, [&](const core::Ignore& i) { return i.mask == mask; }))
                m.client.ignores.push_back({mask, core::Ignore::all});
            o.save = true;
            break;
        }
        case Ask::save_text: {
            std::vector<std::string> lines;
            if (s != nullptr)
                for (const core::Line& l : s->lines) {
                    const auto [left, right] = irc::split_tab(l.text);
                    lines.push_back(std::format("{} {}\t{}", date(l.at), irc::strip_irc(left), irc::strip_irc(right)));
                }
            say(m, write_file(v, lines));
            break;
        }
        case Ask::save_urls: say(m, write_file(v, m.client.urls)); break;
        case Ask::save_raw: {
            std::vector<std::string> lines;
            for (const RawEntry& e : m.tools.raw)
                if (e.server == m.tools.raw_server) lines.push_back((e.out ? "<< " : ">> ") + e.text);
            say(m, write_file(v, lines));
            break;
        }
        case Ask::save_list: {
            std::vector<std::string> lines;
            for (const auto& r : m.tools.cl.channels) lines.push_back(std::format("{}\t{}\t{}", r[0], r[1], r[2]));
            say(m, write_file(v, lines));
            break;
        }
        case Ask::search: break;   // the program searches: it knows the chat view
    }
}

/// Stay online: give an entry the caret.
inline void bnc_focus(Model& m, int row) {
    BouncerSetup& b = m.tools.bnc;
    b.row = row;
    networks::focus_field(m, Field::bnc, false);
    b.row = row;
}

/// Stay online's Connect on the networks page (or when the bouncer has
/// added them): make the entries, connect, close.
inline void bnc_connect(Model& m, Out& o) {
    std::vector<std::size_t> idx;
    if (!bnc::apply_networks(m, idx)) return;   // the bouncer is adding networks first
    BouncerSetup& b = m.tools.bnc;
    if (!b.add_errors.empty()) {
        std::string why;
        for (const auto& e : b.add_errors) why += (why.empty() ? "" : "; ") + e;
        say(m, "The bouncer couldn't add every network: " + why);
    }
    b.v.password.clear();
    b.sig.clear();
    close(m, Tool::bouncer);
    o.save = true;
    o.connect = std::move(idx);
}

/// Keep me online on my network: log in with the account, ask to stay on.
inline void bnc_keep_online(Model& m, Out& o) {
    ui::StayOnline& v = m.tools.bnc.v;
    if (v.pnet < 0 || v.pnet >= static_cast<int>(v.pnets.size())) return;
    for (std::size_t i = 0; i < m.networks.size(); ++i) {
        core::NetworkConfig& n = m.networks[i];
        if (n.name != v.pnets[static_cast<std::size_t>(v.pnet)]) continue;
        n.sasl_user = v.account;
        n.sasl_password = v.ppass;
        n.autoconnect = true;
        const std::string always = "msg NickServ SET always-on true";
        if (!std::ranges::contains(n.commands, always)) n.commands.push_back(always);
        v.ppass.clear();
        close(m, Tool::bouncer);
        o.save = true;
        o.connect = {i};
        return;
    }
}

/// Stay online: a click.
inline void bnc_hit(Model& m, const msg::ToolHit& x, Out& o) {
    BouncerSetup& b = m.tools.bnc;
    ui::StayOnline& v = b.v;
    const auto go = [&](int step) {
        bnc::stop(b);
        v.step = step;
        v.busy = false;
        if (m.field == Field::bnc) networks::focus_field(m, Field::none, false);
        if (step == 1) { b.sig.clear(); bnc_focus(m, v.host.empty() ? 0 : v.user.empty() ? 1 : 2); }
    };
    switch (x.part) {
        case on_cat: go(x.i == 0 ? 1 : x.i == 1 ? 3 : 4); break;
        case on_toggle: v.trust = !v.trust; break;   // the check runs again (refresh sees the change)
        case on_check:
            if (x.i >= 0 && x.i < static_cast<int>(v.nets.size()) && !v.busy) v.nets[static_cast<std::size_t>(x.i)].chosen = !v.nets[static_cast<std::size_t>(x.i)].chosen;
            break;
        case on_row: {   // a network to keep me online on: check it can
            if (x.i < 0 || x.i >= static_cast<int>(v.pnets.size())) break;
            v.pnet = x.i;
            for (const core::NetworkConfig& n : m.networks)
                if (n.name == v.pnets[static_cast<std::size_t>(x.i)]) {
                    if (v.account.empty()) v.account = !n.sasl_user.empty() ? n.sasl_user : m.user.nick1;
                    bnc::start(m, bnc::Goal::persist, {n.host, n.port, n.tls});
                }
            break;
        }
        case on_head: {
            static constexpr std::string_view urls[] = {"https://soju.im", "https://wiki.znc.in", "https://ergo.chat"};
            if (x.i >= 0 && x.i < 3) o.open_urls.emplace_back(urls[x.i]);
            break;
        }
        case on_spin_up: case on_spin_down: {   // your bouncers: Connect / Disconnect, Forget
            if (x.i < 0 || x.i >= static_cast<int>(v.mine.size())) break;
            ui::BncMine& mine = v.mine[static_cast<std::size_t>(x.i)];
            const std::string host = mine.host;
            if (x.part == on_spin_down && !mine.forget_armed) { mine.forget_armed = true; break; }
            for (const core::Server& s : m.client.servers()) {
                const bool its = std::ranges::any_of(m.networks, [&](const core::NetworkConfig& n) { return n.bouncer == host && n.name == s.cfg.name; });
                if (its && s.state != core::LinkState::offline && (x.part == on_spin_down || mine.online > 0))
                    for (auto& e : m.client.disconnect(s.id, {}, core::Clock::now())) o.fx.push_back(std::move(e));
            }
            if (x.part == on_spin_down) {
                std::erase_if(m.networks, [&](const core::NetworkConfig& n) { return n.bouncer == host; });
                o.save = true;
            } else if (mine.online == 0) {
                for (std::size_t i = 0; i < m.networks.size(); ++i) if (m.networks[i].bouncer == host) o.connect.push_back(i);
            }
            break;
        }
        case on_button:
            if (x.i == 1) { bnc::stop(b); close(m, Tool::bouncer); break; }
            if (x.i == 0) { go(v.step == 2 ? 1 : 0); break; }
            if (v.step == 1 && v.can_next) { bnc::fill_networks(m); go(2); }
            else if (v.step == 2 && !v.busy) bnc_connect(m, o);
            else if (v.step == 3 && v.pstatus == ui::BncStatus::ok && !v.account.empty() && !v.ppass.empty()) bnc_keep_online(m, o);
            else if (v.step == 4) go(0);
            break;
        default: break;
    }
}

/// The Theme dropdown shows the theme under the pointer (or the keys) on
/// every window while it is open.
inline void preview_theme(Model& m) {
    ToolsState& ts = m.tools;
    if (ts.theme_before.empty()) return;
    const auto rows = pref_rows(ts.prefs, m.win.menu.mac);
    if (ts.prefs.open < 0 || ts.prefs.open >= static_cast<int>(rows.size()) || rows[static_cast<std::size_t>(ts.prefs.open)].label != "Theme") return;
    const auto all = skins();
    if (ts.prefs.hover >= 0 && ts.prefs.hover < static_cast<int>(all.size())) m.theme = std::string{all[static_cast<std::size_t>(ts.prefs.hover)].id};
}
/// Close the open dropdown without a pick: a previewed theme goes back.
inline void close_dropdown(Model& m) {
    ToolsState& ts = m.tools;
    if (!ts.theme_before.empty()) { m.theme = ts.theme_before; ts.theme_before.clear(); }
    ts.prefs.open = -1;
}

inline void handle(Model& m, const msg::ToolHit& x, Out& o) {
    ToolsState& ts = m.tools;
    const bool twice = x.count >= 2;
    const auto pick = [&](int& sel, int i) { sel = i; };
    switch (x.tool) {
        case Tool::bouncer: bnc_hit(m, x, o); break;
        case Tool::about:
            if (x.part == on_cat) { ts.about_page = std::clamp(x.i, 0, 2); ts.about_scroll.offset = {}; }
            else if (x.i == 3) o.open_urls.emplace_back(ui::website);
            else close(m, x.tool);
            break;
        case Tool::raw_log:
            if (x.i == 0) std::erase_if(ts.raw, [&](const RawEntry& e) { return e.server == ts.raw_server; });
            else ask(m, Ask::save_raw, "Save Raw Log - ircpp", "Save to:", std::format("~/ircpp-raw-{}.log", net_name(m, ts.raw_server)));
            break;
        case Tool::url_grabber:
            if (x.part == on_row) {
                pick(ts.url_sel, x.i);
                if (twice && x.i < static_cast<int>(m.client.urls.size())) o.open_urls.push_back(m.client.urls[static_cast<std::size_t>(x.i)]);
            } else if (x.i == 0) { m.client.urls.clear(); ts.url_sel = -1; }
            else if (x.i == 1 && ts.url_sel >= 0 && ts.url_sel < static_cast<int>(m.client.urls.size())) o.clipboard = m.client.urls[static_cast<std::size_t>(ts.url_sel)];
            else if (x.i == 2) ask(m, Ask::save_urls, "Save URLs - ircpp", "Save to:", "~/ircpp-urls.txt");
            break;
        case Tool::mentions:
            if (x.part == on_row) {
                pick(ts.mention_sel, x.i);
                if (twice && x.i < static_cast<int>(m.client.mention_log.size())) {
                    const core::Mention& mn = m.client.mention_log[static_cast<std::size_t>(x.i)];
                    for (const core::Session& s : m.client.sessions()) {
                        const core::Server* srv = m.client.server(s.server);
                        if (srv && srv->cfg.name == mn.network && srv->isupport.casemap.equal(s.name, mn.where)) focus_session(m, s.id, o);
                    }
                }
            } else { m.client.mention_log.clear(); ts.mention_sel = -1; }
            break;
        case Tool::channel_list: {
            ChannelListState& cl = ts.cl;
            const auto join_selected = [&] {
                if (cl.selected >= 0 && cl.selected < static_cast<int>(cl.channels.size()))
                    run(m, ts.cl_server, "/join " + cl.channels[static_cast<std::size_t>(cl.selected)][0], o);
            };
            if (x.part == on_row) { cl.selected = x.i; if (twice) join_selected(); }
            else if (x.part == on_head) {
                if (cl.sort_column == x.i) cl.ascending = !cl.ascending;
                else { cl.sort_column = x.i; cl.ascending = x.i != 1; }
            }
            else if (x.part == on_check) (x.i == 0 ? cl.in_name : cl.in_topic) = !(x.i == 0 ? cl.in_name : cl.in_topic);
            else if (x.part == on_spin_up || x.part == on_spin_down) step_spin(x.i == 0 ? cl.min_users : cl.max_users, x.part == on_spin_up ? 1 : -1);
            else if (x.i == 0) join_selected();
            else if (x.i == 1) ask(m, Ask::save_list, "Save Channel List - ircpp", "Save to:", std::format("~/ircpp-channels-{}.txt", net_name(m, ts.cl_server)));
            else if (x.i == 2) for (auto& e : m.client.request_listing(ts.cl_server)) o.fx.push_back(std::move(e));
            break;
        }
        case Tool::ban_list: {
            const auto rows = ban_rows(m);
            const core::Session* s = m.client.session(ts.bl_session);
            constexpr char modes[] = {'b', 'e', 'I', 'q'};
            const auto unset = [&](const std::vector<const core::MaskEntry*>& which) {
                if (s == nullptr) return;
                // one MODE line per mode, up to the server's MODES at a time
                const core::Server* srv = m.client.server(s->server);
                const std::size_t per = static_cast<std::size_t>(std::max(srv ? srv->isupport.modes : 3, 1));
                for (std::size_t i = 0; i < which.size(); i += per) {
                    std::string flags = "-", args;
                    for (std::size_t k = i; k < std::min(which.size(), i + per); ++k) { flags += which[k]->mode; args += " " + which[k]->mask; }
                    run(m, s->server, std::format("/quote MODE {} {}{}", s->name, flags, args), o);
                }
            };
            if (x.part == on_row) {
                if (const auto it = std::ranges::find(ts.bl_sel, x.i); it != ts.bl_sel.end()) ts.bl_sel.erase(it);
                else ts.bl_sel.push_back(x.i);
            } else if (x.part == on_check) {
                auto& on = ts.bl_modes[static_cast<std::size_t>(x.i)];
                on = !on;
                if (on && s) for (auto& e : m.client.request_masks(s->id, modes[x.i])) o.fx.push_back(std::move(e));
                ts.bl_sel.clear();
            } else if (x.i == 0 || x.i == 1) {   // Remove, Crop
                std::vector<const core::MaskEntry*> which;
                for (std::size_t r = 0; r < rows.size(); ++r)
                    if (std::ranges::contains(ts.bl_sel, static_cast<int>(r)) == (x.i == 0)) which.push_back(rows[r]);
                unset(which);
                ts.bl_sel.clear();
            } else if (x.i == 2) { unset(rows); ts.bl_sel.clear(); }
            else if (x.i == 3 && s) {
                for (int k = 0; k < 4; ++k)
                    if (ts.bl_modes[static_cast<std::size_t>(k)]) for (auto& e : m.client.request_masks(s->id, modes[k])) o.fx.push_back(std::move(e));
                ts.bl_sel.clear();
            }
            break;
        }
        case Tool::friends: {
            const auto rows = friend_rows(m);
            if (x.part == on_row) { ts.fr_sel = x.i; break; }
            if (x.i == 0) ask(m, Ask::add_friend, "Add a Friend - ircpp", "Nick to watch:");
            else if (ts.fr_sel >= 0 && ts.fr_sel < static_cast<int>(rows.size())) {
                const FriendRow& f = rows[static_cast<std::size_t>(ts.fr_sel)];
                if (x.i == 1) { for (auto& e : m.client.remove_friend(f.nick)) o.fx.push_back(std::move(e)); o.save = true; }
                else if (x.i == 2) run(m, f.server, "/query " + f.nick, o);
            }
            break;
        }
        case Tool::ignore_list: {
            auto& ig = m.client.ignores;
            if (x.part == on_toggle) {
                const int r = x.i / 16, c = x.i % 16;   // columns: mask, then the seven toggles
                constexpr unsigned bit[] = {0, core::Ignore::channel, core::Ignore::priv, core::Ignore::notice, core::Ignore::ctcp,
                                            core::Ignore::dcc, core::Ignore::invite, core::Ignore::unignore};
                if (r < static_cast<int>(ig.size()) && c >= 1 && c <= 7) ig[static_cast<std::size_t>(r)].what ^= bit[c];
                ts.ig_sel = r;
                o.save = true;
            } else if (x.part == on_row) ts.ig_sel = x.i;
            else if (x.i == 0) ask(m, Ask::add_ignore, "Ignore - ircpp", "Nick or mask to ignore:");
            else if (x.i == 1 && ts.ig_sel >= 0 && ts.ig_sel < static_cast<int>(ig.size())) { ig.erase(ig.begin() + ts.ig_sel); o.save = true; }
            else if (x.i == 2) { ig.clear(); ts.ig_sel = -1; o.save = true; }
            break;
        }
        case Tool::jump_to: {
            ts.jump.selected = x.i;
            const auto rows = jump_matches(ts.jump);
            if (twice && x.i < static_cast<int>(rows.size())) {
                focus_session(m, jump_target(m, rows[static_cast<std::size_t>(x.i)]), o);
                close(m, x.tool);
            }
            break;
        }
        case Tool::char_chart: {
            const auto& chart = char_chart_rows();
            const std::size_t r = static_cast<std::size_t>(x.i / 32), c = static_cast<std::size_t>(x.i % 32);
            if (r < chart.size()) {
                const auto cps = ui::detail::code_points(chart[r]);
                if (c < cps.size()) o.insert = cps[c].first;
            }
            break;
        }
        case Tool::prompt:
            if (x.i == 1) answer(m, o);
            else close(m, x.tool);
            break;
        case Tool::preferences: {
            PrefsState& p = ts.prefs;
            p.live = live_prefs(m);
            const auto rows = pref_rows(p, m.win.menu.mac);
            if (x.part == on_dismiss) { close_dropdown(m); break; }
            if (x.part == on_preview) { p.hover = x.i; preview_theme(m); break; }
            if (x.part == on_pick) {
                if (p.open >= 0 && p.open < static_cast<int>(rows.size())) {
                    const Setting& r = rows[static_cast<std::size_t>(p.open)];
                    const auto c = pref_choices(r.label, p.fonts);
                    if (x.i >= 0 && x.i < static_cast<int>(c.size())) {
                        ts.theme_before.clear();   // the preview becomes the choice
                        set_pref(m, r, c[static_cast<std::size_t>(x.i)], o);
                    }
                }
                p.open = -1;
                break;
            }
            close_dropdown(m);
            if (x.part == on_close) { close(m, x.tool); o.save = true; break; }
            if (x.part == on_cat) {
                int k = 0;
                for (const auto& [group, pages] : pref_categories())
                    for (const auto& pg : pages) if (k++ == x.i) p.page = pg;
                p.scroll.offset = {};
                if (m.field == Field::pref) networks::focus_field(m, Field::none, false);
                p.edit.row = -1;
                break;
            }
            if (x.i < 0 || x.i >= static_cast<int>(rows.size())) break;
            const Setting& r = rows[static_cast<std::size_t>(x.i)];
            switch (x.part) {
                case on_pref:
                    if (r.kind == Setting::toggle || r.kind == Setting::toggle_right) set_pref(m, r, r.value == "1" ? "0" : "1", o);
                    else if (r.kind == Setting::button_) pref_button(m, r.label);
                    else if (r.kind == Setting::combo_) {
                        // open its list under it, the current choice lit
                        const auto c = pref_choices(r.label, p.fonts);
                        p.open = x.i;
                        p.open_at = x.at;
                        const auto it = std::ranges::find(c, r.value);
                        p.hover = it == c.end() ? 0 : static_cast<int>(it - c.begin());
                        if (r.label == "Theme") ts.theme_before = m.theme.empty() ? std::string{skins()[0].id} : m.theme;
                        if (ScrollState* sc = &m.scrolls["pref-dd"]) { sc->offset = {}; dropdown_reveal(*sc, p.hover, Look::of(m.theme, m.dark).ui_size); }
                    }
                    break;
                case on_spin_up: case on_spin_down: {
                    std::string v = r.value;
                    const SpinRange sr = pref_spin(r.label);
                    step_spin(v, x.part == on_spin_up ? sr.step : -sr.step, sr.lo, sr.hi);
                    set_pref(m, r, v, o);
                    break;
                }
                default: break;
            }
            break;
        }
        case Tool::text_events: {
            TextEventsState& te = ts.te;
            if (x.part == on_row) {
                commit_cell(m);
                te.selected = x.i;
                if (twice && x.i < static_cast<int>(te.events.size())) {
                    te.edit = x.i;
                    te.edit_text = te.events[static_cast<std::size_t>(x.i)].format;
                    networks::focus_field(m, Field::te_cell, false);
                    te.edit = x.i;
                }
                if (x.i < static_cast<int>(te.events.size())) {
                    te.preview.lines.clear();
                    te.preview.lines.push_back({"", format_event(te.events[static_cast<std::size_t>(x.i)].format,
                                                                 sample_args(te.events[static_cast<std::size_t>(x.i)]))});
                }
                break;
            }
            commit_cell(m);
            if (x.i == 0) {   // Save As: the formats that differ, one per line
                std::vector<std::string> lines;
                for (const core::EventFormat& e : te.events) lines.push_back(e.name + " = " + e.format);
                say(m, write_file("~/ircpp-events.conf", lines));
            } else if (x.i == 1) {   // Load From: the defaults
                te.events = core::default_text_events();
                m.client.formats() = te.events;
                o.save = true;
            } else if (x.i == 2) {   // Test All
                te.preview.lines.clear();
                for (const core::EventFormat& e : te.events) te.preview.lines.push_back({"", format_event(e.format, sample_args(e))});
                te.preview.scroll.offset.y = 1e9f;
            } else close(m, x.tool);
            break;
        }
        case Tool::keys:
            if (x.part == on_row) ts.keys.selected = x.i;
            else if (x.i <= 1) message(m, "Keyboard Shortcuts - ircpp", "These are ircpp's shortcuts. Changing them isn't supported yet.");
            else close(m, x.tool);
            break;
        case Tool::edit_list: {
            EditListState& el = ts.el;
            if (x.part == on_row) {
                commit_cell(m);
                el.selected = x.i;
                if (twice) edit_cell(m, 0);
                break;
            }
            commit_cell(m);
            if (x.i == 0) { el.rows.push_back({"", ""}); el.selected = static_cast<int>(el.rows.size()) - 1; el.scroll.offset.y = 1e9f; edit_cell(m, 0); }
            else if (x.i == 1 && el.selected >= 0 && el.selected < static_cast<int>(el.rows.size())) {
                el.rows.erase(el.rows.begin() + el.selected);
                el.selected = std::min(el.selected, static_cast<int>(el.rows.size()) - 1);
            } else if (x.i == 2) close(m, x.tool);
            else if (x.i == 3) {
                std::erase_if(el.rows, [](const auto& r) { return r.empty() || (r[0].empty() && (r.size() < 2 || r[1].empty())); });
                const auto it = std::ranges::find(ts.lists, ts.el_which, &std::pair<std::string, std::vector<std::vector<std::string>>>::first);
                if (it != ts.lists.end()) it->second = el.rows;
                else ts.lists.emplace_back(ts.el_which, el.rows);
                apply_prefs(m);
                o.save = true;
                close(m, x.tool);
            }
            break;
        }
        case Tool::plugins:
            message(m, "Plugins and Scripts - ircpp", "ircpp doesn't load plugins or scripts yet.");
            break;
        case Tool::dcc_chat:
        case Tool::transfers:
            if (x.part == on_button && x.i == 4) o.open_folder = expand("~/Downloads").string();
            break;
        case Tool::message: answer_paste(m, m.paste_lines.empty() ? 0 : x.i, o); close(m, x.tool); break;
        case Tool::count_: break;
    }
}

/// A tool window's own keys; false: the key is for its entry.
inline bool key(Model& m, Tool t, Key k, Mods mods, Out& o) {
    ToolsState& ts = m.tools;
    const auto step = [&](int& sel, int n) {
        if (n <= 0) return true;
        sel = std::clamp(sel + (k == Key::down ? 1 : -1), 0, n - 1);
        return true;
    };
    const bool cell = m.field == Field::te_cell || m.field == Field::el_cell;
    // an open Settings dropdown takes the keys: Up/Down pick, Enter takes it, Esc closes it
    if (t == Tool::preferences && ts.prefs.open >= 0) {
        PrefsState& p = ts.prefs;
        const auto rows = pref_rows(p, m.win.menu.mac);
        const int n = p.open < static_cast<int>(rows.size())
            ? static_cast<int>(pref_choices(rows[static_cast<std::size_t>(p.open)].label, p.fonts).size()) : 0;
        if (k == Key::escape) { close_dropdown(m); return true; }
        if (k == Key::enter) { handle(m, {t, on_pick, p.hover, 1}, o); return true; }
        if ((k == Key::up || k == Key::down) && n > 0) {
            p.hover = std::clamp(p.hover + (k == Key::down ? 1 : -1), 0, n - 1);
            dropdown_reveal(m.scrolls["pref-dd"], p.hover, Look::of(m.theme, m.dark).ui_size);
            preview_theme(m);
            return true;
        }
    }
    if (k == Key::escape) {
        if (cell) { networks::focus_field(m, Field::none, false); ts.te.edit = -1; ts.el.edit_col = -1; return true; }
        close(m, t);
        return true;
    }
    if (k == Key::enter) {
        if (cell) { commit_cell(m); return true; }
        switch (t) {
            case Tool::prompt: answer(m, o); return true;
            case Tool::jump_to: {
                const auto rows = jump_matches(ts.jump);
                if (!rows.empty()) focus_session(m, jump_target(m, rows[static_cast<std::size_t>(std::clamp(ts.jump.selected, 0, static_cast<int>(rows.size()) - 1))]), o);
                close(m, t);
                return true;
            }
            case Tool::channel_list: handle(m, {t, on_button, 0, 1}, o); return true;
            case Tool::text_events: handle(m, {t, on_row, ts.te.selected, 2}, o); return true;
            case Tool::edit_list: edit_cell(m, 0); return true;
            case Tool::url_grabber: handle(m, {t, on_row, ts.url_sel, 2}, o); return true;
            case Tool::mentions: handle(m, {t, on_row, ts.mention_sel, 2}, o); return true;
            case Tool::message: answer_paste(m, 2, o); close(m, t); return true;
            case Tool::about: close(m, t); return true;
            case Tool::preferences: if (m.field == Field::pref) { networks::focus_field(m, Field::none, false); return true; } return false;
            case Tool::bouncer: handle(m, {t, on_button, 2, 1}, o); return true;
            default: return false;
        }
    }
    if (k == Key::tab && t == Tool::bouncer) {
        // the entries of the page showing, in order
        BouncerSetup& b = ts.bnc;
        const int step = b.v.step;
        const int first = step == 1 ? 0 : step == 2 ? 3 : step == 3 ? 5 : -1;
        if (first < 0) return true;
        const int n = step == 1 ? 3 : 2;
        const int at = m.field == Field::bnc && b.row >= first && b.row < first + n ? b.row - first : -1;
        const int next = first + (at + (mods.shift ? n - 1 : 1) + n) % n;
        b.row = next;
        networks::focus_field(m, Field::bnc, true);
        b.row = next;
        return true;
    }
    if (k == Key::tab && m.field == Field::el_cell) {
        const int next = ts.el.edit_col == 0 ? 1 : 0;
        commit_cell(m);
        edit_cell(m, next);
        return true;
    }
    if ((k == Key::up || k == Key::down) && !cell) {
        switch (t) {
            case Tool::jump_to: return step(ts.jump.selected, static_cast<int>(jump_matches(ts.jump).size()));
            case Tool::url_grabber: return step(ts.url_sel, static_cast<int>(m.client.urls.size()));
            case Tool::mentions: return step(ts.mention_sel, static_cast<int>(m.client.mention_log.size()));
            case Tool::channel_list: return step(ts.cl.selected, static_cast<int>(ts.cl.channels.size()));
            case Tool::friends: return step(ts.fr_sel, static_cast<int>(friend_rows(m).size()));
            case Tool::ignore_list: return step(ts.ig_sel, static_cast<int>(m.client.ignores.size()));
            case Tool::text_events: return step(ts.te.selected, static_cast<int>(ts.te.events.size()));
            case Tool::keys: return step(ts.keys.selected, static_cast<int>(ts.keys.keys.size()));
            case Tool::edit_list: return step(ts.el.selected, static_cast<int>(ts.el.rows.size()));
            default: return false;
        }
    }
    (void)mods;
    return false;
}

/// The entry a tool window types into when nothing else has the caret.
[[nodiscard]] inline Field default_field(Tool t) {
    switch (t) {
        case Tool::jump_to: return Field::jump;
        case Tool::prompt: return Field::prompt;
        case Tool::channel_list: return Field::cl_find;
        default: return Field::none;
    }
}

}  // namespace ircpp::app::tools
