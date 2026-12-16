#pragma once
// app/view_sync.hpp — mirror the client's state into the main window's view
//
// The UI kit draws plain view structs (ui::MainWindowState); the client keeps
// its own model (core::Client). sync() copies one into the other after every
// update, cheaply: the tree is rebuilt (it's small), chat lines are appended
// incrementally, the user list is rebuilt only when its revision moves.

#include <ircpp/core/client.hpp>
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
[[nodiscard]] inline std::string stamp(core::Time t) {
    const std::tm tm = local(t);
    char buf[16];
    std::strftime(buf, sizeof buf, "%H:%M ", &tm);
    return buf;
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
inline void append(ui::ChatState& chat, ViewSync& vs, const core::Session& s, std::size_t abs, std::string_view me,
                   const irc::CaseMap& cm) {
    const core::Line& l = s.lines[abs - s.first_line];
    if (const int d = day_of(l.at); d != vs.last_day) {
        if (vs.last_day >= 0) chat.lines.push_back({"", day_label(l.at), true});
        vs.last_day = d;
    }
    ui::ChatLine v{stamp(l.at), l.text};
    v.line = abs;
    v.msgid = l.msgid;
    v.bot = l.bot;
    v.mine = !l.nick.empty() && cm.equal(l.nick, me);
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
    chat.lines.push_back(std::move(v));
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
        vs = {};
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
        if (switched) chat.new_lines = 0;
        chat.scroll.offset.y = keep ? was : 1.0e9f;   // else stuck to the bottom
        vs.shown = s->id;
        vs.last_day = -1;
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
        }
    }
    vs.upto = s->line_count();
    chat.loading_older = s->history_loading;
    v.input.typing = detail::typing_text(*s, me, cm);
    // the marker line: under the last line read before you came back
    chat.marker_after = -1;
    if (s->marker && *s->marker < s->line_count() && *s->marker > vs.first) {
        // view rows include day separators, so count real lines to find it
        std::size_t real = vs.first;
        for (std::size_t i = 0; i < chat.lines.size(); ++i) {
            if (chat.lines[i].day) continue;
            if (++real == *s->marker) { chat.marker_after = static_cast<int>(i); break; }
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
