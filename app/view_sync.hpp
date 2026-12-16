#pragma once
// app/view_sync.hpp — mirror the client's state into the main window's view
//
// The UI kit draws plain view structs (ui::MainWindowState); the client keeps
// its own model (core::Client). sync() copies one into the other after every
// update, cheaply: the tree is rebuilt (it's small), chat lines are appended
// incrementally, the user list is rebuilt only when its revision moves.

#include <ircpp/core/client.hpp>
#include <ircpp/core/thread.hpp>
#include <ircpp/ui/main_window.hpp>

#include <algorithm>
#include <cstdint>
#include <ctime>
#include <string>
#include <vector>

namespace ircpp::app {

/// How far the view has caught up with the client.
struct ViewSync {
    core::SessionId shown{};             ///< the session the chat box shows
    std::size_t     upto = 0;            ///< its lines before this (absolute) are in the view
    std::size_t     first = 0;           ///< the absolute number of the view's first line
    std::uint64_t   members_rev = ~0ull;
    std::uint64_t   edit_rev = ~0ull;           ///< the session's lines changed in place (history, reactions, deletes)
    int             last_day = -1;       ///< for day separators
    bool            fold_meta = true;    ///< runs of joins, parts, nick and mode changes fold to one line
    /// the folds opened by hand: (session, absolute number of the run's first line)
    std::vector<std::pair<core::SessionId, std::size_t>> open_folds;
    int             run_head = -1;       ///< the view line of the fold that's still growing (-1: none)
    std::size_t     run_end = 0;         ///< ... and the absolute line after its last one

    [[nodiscard]] bool is_open(core::SessionId s, std::size_t abs) const noexcept {
        return std::ranges::contains(open_folds, std::pair{s, abs});
    }
    void toggle(core::SessionId s, std::size_t abs) {
        if (const auto it = std::ranges::find(open_folds, std::pair{s, abs}); it != open_folds.end()) open_folds.erase(it);
        else open_folds.emplace_back(s, abs);
        edit_rev = ~0ull;   // lay the chat out again
    }
};

/// Where each tree row points, and which servers are folded.
struct Rows {
    std::vector<core::SessionId> sessions;
    std::vector<core::SessionId> collapsed;

    [[nodiscard]] int row_of(core::SessionId id) const noexcept {
        const auto it = std::ranges::find(sessions, id);
        return it == sessions.end() ? -1 : static_cast<int>(it - sessions.begin());
    }
    [[nodiscard]] core::SessionId at(int row) const noexcept {
        return row >= 0 && row < static_cast<int>(sessions.size()) ? sessions[static_cast<std::size_t>(row)] : core::SessionId{};
    }
};

inline constexpr std::size_t max_view_lines = 500;

namespace detail {

[[nodiscard]] inline std::tm local(core::Time t) {
    const std::time_t tt = core::Clock::to_time_t(t);
    std::tm tm{};
    localtime_r(&tt, &tm);
    return tm;
}
/// The chat's time format (Settings → Appearance → Timestamp format).
[[nodiscard]] inline std::string& stamp_format() {
    static std::string f = "%H:%M ";
    return f;
}
[[nodiscard]] inline std::string stamp(core::Time t) {
    const std::tm tm = local(t);
    char buf[24];
    if (std::strftime(buf, sizeof buf, stamp_format().c_str(), &tm) == 0) return {};
    std::string s = buf;
    if (s.starts_with('0') && stamp_format().starts_with("%I")) s.erase(0, 1);   // "1:45 PM", not "01:45 PM"
    return s;
}
[[nodiscard]] inline int day_of(core::Time t) {
    const std::tm tm = local(t);
    return tm.tm_year * 400 + tm.tm_yday;
}
[[nodiscard]] inline std::string day_label(core::Time t) {
    const std::tm tm = local(t);
    char buf[48];
    std::strftime(buf, sizeof buf, "%A, %d %B %Y", &tm);
    return buf;
}

[[nodiscard]] constexpr ui::ChanKind kind_of(core::Kind k) noexcept {
    switch (k) {
        case core::Kind::server:  return ui::ChanKind::server;
        case core::Kind::channel: return ui::ChanKind::channel;
        case core::Kind::query:   return ui::ChanKind::dialog;
    }
    return ui::ChanKind::channel;
}
[[nodiscard]] constexpr ui::Activity activity_of(core::Activity a) noexcept {
    return static_cast<ui::Activity>(static_cast<int>(a));
}

/// One client line as a view line, with what IRCv3 gave it.
[[nodiscard]] inline ui::ChatLine view_line(const core::Session& s, std::size_t abs, std::string_view me, const irc::CaseMap& cm) {
    const core::Line& l = s.lines[abs - s.first_line];
    ui::ChatLine v{stamp(l.at), l.text};
    v.line = abs;
    v.msgid = l.msgid;
    v.bot = l.bot;
    v.mine = !l.nick.empty() && cm.equal(l.nick, me);
    v.hilight = l.highlight;
    if (core::is_talk(l.ev) || core::is_action(l.ev)) v.nick = l.nick;
    // "alice: ..." in a channel: who it's for, and (when what she said isn't
    // right above it) what it answers, quoted the way an IRCv3 reply is
    if (s.kind == core::Kind::channel && core::is_talk(l.ev)) {
        const std::string plain = irc::strip_irc(irc::split_tab(l.text).right);
        std::optional<std::size_t> prev;
        std::optional<std::string> to = core::addressed_to(plain, s.members, l.nick, cm);
        if (to) prev = core::answered_line(s, abs, *to, cm);
        else if (const auto w = core::address_word(plain); w && !cm.equal(*w, l.nick))   // someone who spoke lately and left
            if ((prev = core::answered_line(s, abs, *w, cm))) to = s.lines[*prev - s.first_line].nick;
        if (to) {
            v.to_nick = std::move(*to);
            // the address in the addressee's colour, bold
            const auto sp = irc::split_tab(v.text);
            std::string right{sp.right};
            const std::size_t k = !right.empty() && right[0] == '@' ? 1 : 0;
            if (right.size() >= k + v.to_nick.size() && cm.equal(std::string_view{right}.substr(k, v.to_nick.size()), v.to_nick)) {
                right.insert(k + v.to_nick.size(), "\x0f");
                right.insert(k, std::format("\x02\x03{:02}", core::nick_color(v.to_nick)));
                v.text = std::string{sp.left} + "\t" + right;
            }
            if (l.reply_to.empty() && prev && !core::right_after(s, *prev, abs)) {
                const core::Line& p = s.lines[*prev - s.first_line];
                v.reply_line = *prev;
                v.reply_nick = p.nick;
                std::string t = irc::strip_irc(irc::split_tab(p.text).right);
                if (t.size() > 140) t = t.substr(0, 140) + "\u2026";
                v.reply_text = std::move(t);
            }
        }
    }
    if (!l.reply_to.empty()) {
        v.reply_msgid = l.reply_to;
        for (auto it = s.lines.rbegin(); it != s.lines.rend(); ++it)
            if (it->msgid == l.reply_to) {
                v.reply_nick = it->nick;
                std::string t = irc::strip_irc(irc::split_tab(it->text).right);
                if (t.size() > 140) t = t.substr(0, 140) + "\u2026";
                v.reply_text = std::move(t);
                break;
            }
        if (v.reply_nick.empty()) v.reply_nick = "\u2026";
    }
    for (const core::Reaction& r : l.reactions) {
        ui::ChatReaction cr{r.emoji, static_cast<int>(r.nicks.size()), false, {}};
        for (const std::string& n : r.nicks) {
            cr.mine = cr.mine || cm.equal(n, me);
            cr.who += (cr.who.empty() ? "" : ", ") + n;
        }
        v.reactions.push_back(std::move(cr));
    }
    return v;
}

/// "alice", "alice and bob", "alice, bob and carol", "alice, bob, carol and 4 others"
[[nodiscard]] inline std::string name_list(const std::vector<std::string>& names) {
    std::string out;
    const std::size_t shown = names.size() > 4 ? 3 : names.size();
    for (std::size_t i = 0; i < shown; ++i) {
        if (i > 0) out += i + 1 == shown && shown == names.size() ? " and " : ", ";
        out += names[i];
    }
    if (shown < names.size()) out += std::format(" and {} others", names.size() - shown);
    return out;
}

/// What a run of joins, parts, nick and mode changes adds up to, as one
/// line: "→ alice and bob joined · ← carol left · dave is now dave_".
/// Someone who came and went within the run "joined and left"; someone who
/// went and came back "rejoined". mIRC-coded, nicks in their colours.
[[nodiscard]] inline std::string meta_summary(const core::Session& s, std::size_t from, int n, const irc::CaseMap& cm) {
    struct Who { std::string nick; char first = 0, last = 0; };
    std::vector<Who> who;
    std::vector<std::pair<std::string, std::string>> renames;
    std::vector<std::pair<std::string, std::string>> modes;
    const auto find = [&](std::string_view nick) -> Who* {
        for (Who& w : who) if (cm.equal(w.nick, nick)) return &w;
        return nullptr;
    };
    for (std::size_t abs = from; abs < from + static_cast<std::size_t>(n); ++abs) {
        if (abs < s.first_line || abs - s.first_line >= s.lines.size()) continue;
        const core::Line& l = s.lines[abs - s.first_line];
        switch (l.ev) {
            case core::Ev::join: case core::Ev::part: case core::Ev::part_reason: case core::Ev::quit: {
                Who* w = find(l.nick);
                if (w == nullptr) w = &who.emplace_back(Who{l.nick});
                const char c = l.ev == core::Ev::join ? 'j' : 'p';
                if (w->first == 0) w->first = c;
                w->last = c;
                break;
            }
            case core::Ev::change_nick: {
                if (Who* w = find(l.nick)) w->nick = l.arg;
                // a chain of renames is one: alice -> al -> alice2 is alice -> alice2
                const auto it = std::ranges::find_if(renames, [&](const auto& r) { return cm.equal(r.second, l.nick); });
                if (it == renames.end()) renames.emplace_back(l.nick, l.arg);
                else if (cm.equal(it->first, l.arg)) renames.erase(it);   // and back again: nothing
                else it->second = l.arg;
                break;
            }
            case core::Ev::chan_mode: modes.emplace_back(l.nick, l.arg); break;
            default: break;
        }
    }
    const auto nick = [](std::string_view x) { return std::format("\x03{:02}{}\x0f", core::nick_color(x), x); };
    std::vector<std::string> joined, left, flew, back;
    for (const Who& w : who) {
        std::vector<std::string>& to = w.first == 'j' ? (w.last == 'j' ? joined : flew) : (w.last == 'p' ? left : back);
        to.push_back(nick(w.nick));
    }
    std::vector<std::string> parts;
    if (!joined.empty()) parts.push_back("\x03" "03\u2192\x0f " + name_list(joined) + " joined");
    if (!left.empty()) parts.push_back("\x03" "04\u2190\x0f " + name_list(left) + " left");
    if (!flew.empty()) parts.push_back(name_list(flew) + " joined and left");
    if (!back.empty()) parts.push_back(name_list(back) + " rejoined");
    if (renames.size() == 1) parts.push_back(nick(renames[0].first) + " is now " + nick(renames[0].second));
    else if (!renames.empty()) {
        std::vector<std::string> r;
        for (std::size_t i = 0; i < renames.size() && i < 3; ++i) r.push_back(nick(renames[i].first) + " \u2192 " + nick(renames[i].second));
        if (renames.size() > 3) r.push_back(std::format("{} more", renames.size() - 3));
        parts.push_back("renamed " + name_list(r));
    }
    if (modes.size() == 1) parts.push_back(nick(modes[0].first) + " set \x02" + modes[0].second + "\x02");
    else if (!modes.empty()) parts.push_back(std::format("{} mode changes", modes.size()));
    if (parts.empty()) parts.push_back("nothing changed");   // renamed and back, say
    std::string out = "\x03" "30\u2022\x0f\t";
    for (std::size_t i = 0; i < parts.size(); ++i) out += (i > 0 ? "\x03" "30  \u00b7  \x0f" : "") + parts[i];
    return out;
}

/// Add client line `abs` to the view: a day separator first if the day
/// changed; a join, part, nick or mode change folded into the run before
/// it (the fold's line updated) when folding.
inline void append(ui::ChatState& chat, ViewSync& vs, const core::Session& s, std::size_t abs, std::string_view me,
                   const irc::CaseMap& cm) {
    const core::Line& l = s.lines[abs - s.first_line];
    if (const int d = day_of(l.at); d != vs.last_day) {
        if (vs.last_day >= 0) chat.lines.push_back({"", day_label(l.at), true});
        vs.last_day = d;
        vs.run_head = -1;
    }
    if (vs.fold_meta && core::is_meta(l.ev)) {
        const bool grows = vs.run_head >= 0 && vs.run_head < static_cast<int>(chat.lines.size()) && vs.run_end == abs;
        if (!grows) {
            ui::ChatLine head{stamp(l.at), {}};
            head.line = abs;
            head.fold_open = vs.is_open(s.id, abs);
            vs.run_head = static_cast<int>(chat.lines.size());
            chat.lines.push_back(std::move(head));
        }
        ui::ChatLine& head = chat.lines[static_cast<std::size_t>(vs.run_head)];
        ++head.fold;
        head.text = meta_summary(s, head.line, head.fold, cm);
        vs.run_end = abs + 1;
        if (head.fold_open) chat.lines.push_back(view_line(s, abs, me, cm));
        return;
    }
    vs.run_head = -1;
    chat.lines.push_back(view_line(s, abs, me, cm));
}

/// "alice is typing…", "alice and bob are typing…", "several people are typing…"
[[nodiscard]] inline std::string typing_text(const core::Session& s, std::string_view me, const irc::CaseMap& cm) {
    const auto now = core::Clock::now();
    std::vector<std::string_view> who;
    for (const auto& [n, until] : s.typing)
        if (until > now && !cm.equal(n, me)) who.push_back(n);
    if (who.empty()) return {};
    if (who.size() == 1) return std::format("{} is typing\u2026", who[0]);
    if (who.size() == 2) return std::format("{} and {} are typing\u2026", who[0], who[1]);
    if (who.size() == 3) return std::format("{}, {} and {} are typing\u2026", who[0], who[1], who[2]);
    return "several people are typing\u2026";
}

}  // namespace detail

/// The server row's label: the network's name as configured, else as the
/// server calls itself.
[[nodiscard]] inline std::string network_name(const core::Server& s) {
    if (!s.cfg.name.empty()) return s.cfg.name;
    if (!s.isupport.network.empty()) return s.isupport.network;
    return s.cfg.host;
}

inline void sync(const core::Client& c, ui::MainWindowState& w, Rows& rows, ViewSync& vs) {
    // ── the tree ───────────────────────────────────────────────────────
    w.chans.clear();
    rows.sessions.clear();
    int parent = -1;
    for (const core::Session& s : c.sessions()) {
        ui::ChanItem it;
        it.kind = detail::kind_of(s.kind);
        if (s.kind == core::Kind::server) {
            const core::Server* srv = c.server(s.server);
            it.name = srv ? network_name(*srv) : s.name;
            parent = static_cast<int>(w.chans.size());
        } else {
            it.name = s.name;
            it.parent = parent;
        }
        it.activity = detail::activity_of(s.activity);
        it.unread = s.unread;
        it.mentions = s.mentions;
        it.collapsed = std::ranges::contains(rows.collapsed, s.id);
        w.chans.push_back(std::move(it));
        rows.sessions.push_back(s.id);
    }
    w.current = rows.row_of(c.focused());

    // ── the session in front ──────────────────────────────────────────
    const core::Session* s = c.session(c.focused());
    ui::SessionView& v = w.sess;
    if (s == nullptr) {
        v.chat.lines.clear();
        v.users.clear();
        vs = ViewSync{.fold_meta = vs.fold_meta, .open_folds = std::move(vs.open_folds)};
        return;
    }
    const core::Server* srv = c.server(s->server);
    v.type = s->kind == core::Kind::server ? ui::SessionView::server
           : s->kind == core::Kind::query  ? ui::SessionView::dialog : ui::SessionView::channel;
    v.network = srv ? network_name(*srv) : std::string{};
    v.topic = s->kind == core::Kind::channel ? s->topic
            : s->kind == core::Kind::query   ? std::string{}
            : srv ? std::string{srv->cfg.host} : std::string{};
    v.modes = s->modes;
    if (srv) {
        v.input.nick = srv->nick;
        v.input.away = srv->away;
        v.lag = std::min(static_cast<float>(srv->lag.count()) / 3000.0f, 1.0f);
        w.menu.connected = srv->state != core::LinkState::offline;
        w.menu.away = srv->away;
    }
    v.input.prefix = ui::Prefix::none;
    if (srv)
        for (const core::Member& m : s->members)
            if (srv->isupport.casemap.equal(m.nick, srv->nick)) v.input.prefix = ui::prefix_of(m.top());

    // chat lines: rebuild on a switch, a clear or lines changed in place, else append what's new
    ui::ChatState& chat = v.chat;
    const std::string me = srv ? srv->nick : std::string{};
    const irc::CaseMap cm = srv ? srv->isupport.casemap : irc::CaseMap{};
    const bool switched = vs.shown != s->id;
    const bool rebuild = switched || s->first_line > vs.upto || s->line_count() < vs.upto || s->edit_rev != vs.edit_rev;
    if (rebuild) {
        // the same session changing in place keeps where you are reading
        const bool keep = !switched && chat.scroll.scrollable_y() && !chat.scroll.at_bottom();
        const float was = chat.scroll.offset.y;
        chat.lines.clear();
        ui::chat_select::clear(chat);
        if (switched) { chat.new_lines = 0; chat.follow.clear(); }
        chat.scroll.offset.y = keep ? was : 1.0e9f;   // else stuck to the bottom
        vs.shown = s->id;
        vs.last_day = -1;
        vs.run_head = -1;
        if (switched) vs.members_rev = ~0ull;
        vs.edit_rev = s->edit_rev;
        const std::size_t from = s->lines.size() > max_view_lines ? s->lines.size() - max_view_lines : 0;
        vs.first = s->first_line + from;
        for (std::size_t i = from; i < s->lines.size(); ++i) detail::append(chat, vs, *s, s->first_line + i, me, cm);
    } else {
        const bool at_bottom = !chat.scroll.scrollable_y() || chat.scroll.at_bottom();
        for (std::size_t n = vs.upto; n < s->line_count(); ++n) {
            detail::append(chat, vs, *s, n, me, cm);
            if (!at_bottom) ++chat.new_lines;
        }
        if (at_bottom) chat.scroll.offset.y = 1.0e9f;
        if (chat.lines.size() > max_view_lines + 100) {
            const std::size_t drop = chat.lines.size() - max_view_lines;
            chat.lines.erase(chat.lines.begin(), chat.lines.begin() + static_cast<std::ptrdiff_t>(drop));
            vs.first += drop;
            for (const ui::ChatLine& cl : chat.lines)   // day rows and folds aren't one line each
                if (!cl.day) { vs.first = cl.line; break; }
            vs.run_head = vs.run_head >= static_cast<int>(drop) ? vs.run_head - static_cast<int>(drop) : -1;
        }
    }
    vs.upto = s->line_count();
    chat.loading_older = s->history_loading;
    v.input.typing = detail::typing_text(*s, me, cm);
    // the marker line: under the last line read before you came back
    chat.marker_after = -1;
    if (s->marker && *s->marker < s->line_count() && *s->marker > vs.first) {
        // view rows include day separators and folds, so count real lines to find it
        std::size_t real = vs.first;
        for (std::size_t i = 0; i < chat.lines.size(); ++i) {
            const ui::ChatLine& cl = chat.lines[i];
            const std::size_t n = cl.day ? 0 : cl.fold > 0 ? (cl.fold_open ? 0 : static_cast<std::size_t>(cl.fold)) : 1;
            if (n == 0) continue;
            if ((real += n) >= *s->marker) { chat.marker_after = static_cast<int>(i); break; }
        }
    }

    // the user list
    if (vs.members_rev != s->members_rev) {
        vs.members_rev = s->members_rev;
        v.users.clear();
        v.users.reserve(s->members.size());
        for (const core::Member& m : s->members)
            v.users.push_back({.nick = m.nick, .prefix = ui::prefix_of(m.top()), .away = m.away,
                               .host = m.host.empty() ? std::string{} : m.user + "@" + m.host});
        v.user_sel.clear();
    }
}

}  // namespace ircpp::app
