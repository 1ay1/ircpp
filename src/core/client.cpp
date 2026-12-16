// src/core/client.cpp — the IRC client state machine (see client.hpp)

#include <ircpp/core/client.hpp>

#include <ircpp/core/emoji.hpp>
#include <ircpp/core/log.hpp>
#include <ircpp/irc/ctcp.hpp>
#include <ircpp/irc/format.hpp>
#include <ircpp/irc/numeric.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <ctime>
#include <format>
#include <ranges>
#include <utility>

namespace ircpp::core {

namespace {

// ── small tools ─────────────────────────────────────────────────────────

/// FNV-1a, so commands can be switched on: `case "join"_cmd:`
[[nodiscard]] constexpr std::uint32_t fnv1a(std::string_view s) noexcept {
    std::uint32_t h = 2166136261u;
    for (const char c : s) h = (h ^ static_cast<unsigned char>(c)) * 16777619u;
    return h;
}
constexpr std::uint32_t operator""_cmd(const char* s, std::size_t n) noexcept { return fnv1a({s, n}); }

[[nodiscard]] std::string lower_ascii(std::string_view s) {
    std::string out{s};
    for (char& c : out) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return out;
}

/// first word, and the rest
[[nodiscard]] std::pair<std::string_view, std::string_view> word(std::string_view s) noexcept {
    while (!s.empty() && s.front() == ' ') s.remove_prefix(1);
    const auto sp = s.find(' ');
    if (sp == std::string_view::npos) return {s, {}};
    std::string_view rest = s.substr(sp + 1);
    while (!rest.empty() && rest.front() == ' ') rest.remove_prefix(1);
    return {s.substr(0, sp), rest};
}

[[nodiscard]] std::string join_params(const irc::Message& m, std::size_t from) {
    std::string out;
    for (std::size_t i = from; i < m.params.size(); ++i) {
        if (!out.empty()) out += ' ';
        out += m.params[i];
    }
    return out;
}

/// `*` any run, `?` any one character; both sides already folded.
[[nodiscard]] bool glob(std::string_view p, std::string_view s) noexcept {
    std::size_t pi = 0, si = 0, star = std::string_view::npos, mark = 0;
    while (si < s.size()) {
        if (pi < p.size() && (p[pi] == '?' || p[pi] == s[si])) { ++pi; ++si; }
        else if (pi < p.size() && p[pi] == '*') { star = pi++; mark = si; }
        else if (star != std::string_view::npos) { pi = star + 1; si = ++mark; }
        else return false;
    }
    while (pi < p.size() && p[pi] == '*') ++pi;
    return pi == p.size();
}

/// A bare nick or nick!user becomes a full mask.
[[nodiscard]] std::string full_mask(std::string_view m) {
    std::string r{m};
    if (r.find('!') == std::string::npos && r.find('@') == std::string::npos) r += "!*@*";
    else if (r.find('@') == std::string::npos) r += "@*";
    else if (r.find('!') == std::string::npos) r = "*!" + r;
    return r;
}

/// The links in a line of text (colours stripped): http(s), ftp, irc(s), www.
[[nodiscard]] std::vector<std::string> find_urls(std::string_view raw) {
    const std::string text = irc::strip_irc(raw);
    std::vector<std::string> out;
    std::size_t i = 0;
    while (i < text.size()) {
        std::size_t best = std::string::npos;
        for (std::string_view k : {"https://", "http://", "ftp://", "ircs://", "irc://", "www."}) {
            const auto p = text.find(k, i);
            if (p != std::string::npos && (p == 0 || !std::isalnum(static_cast<unsigned char>(text[p - 1]))) && p < best) best = p;
        }
        if (best == std::string::npos) break;
        std::size_t e = best;
        while (e < text.size() && !std::isspace(static_cast<unsigned char>(text[e])) && text[e] != '<' && text[e] != '>' && text[e] != '"') ++e;
        // trailing punctuation belongs to the sentence, a closing bracket to an opened one
        while (e > best && std::string_view{".,;:!?'"}.find(text[e - 1]) != std::string_view::npos) --e;
        if (e > best && text[e - 1] == ')' && std::count(text.begin() + static_cast<std::ptrdiff_t>(best), text.begin() + static_cast<std::ptrdiff_t>(e), '(') == 0) --e;
        const std::string_view u{text.data() + best, e - best};
        if (u.size() > 8) out.emplace_back(u);
        i = std::max(e, best + 1);
    }
    return out;
}

[[nodiscard]] std::string base64(std::string_view in) {
    static constexpr char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((in.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < in.size(); i += 3) {
        const std::uint32_t n = (static_cast<std::uint32_t>(static_cast<unsigned char>(in[i])) << 16)
                              | (i + 1 < in.size() ? static_cast<std::uint32_t>(static_cast<unsigned char>(in[i + 1])) << 8 : 0u)
                              | (i + 2 < in.size() ? static_cast<std::uint32_t>(static_cast<unsigned char>(in[i + 2])) : 0u);
        out += tbl[(n >> 18) & 63];
        out += tbl[(n >> 12) & 63];
        out += i + 1 < in.size() ? tbl[(n >> 6) & 63] : '=';
        out += i + 2 < in.size() ? tbl[n & 63] : '=';
    }
    return out;
}

[[nodiscard]] std::string when(Time t) {
    const std::time_t tt = Clock::to_time_t(t);
    std::tm tm{};
    localtime_r(&tt, &tm);
    char buf[64];
    std::strftime(buf, sizeof buf, "%a %d %b %Y %H:%M:%S", &tm);
    return buf;
}

[[nodiscard]] Time from_unix(std::string_view s) {
    long long v = 0;
    for (const char c : s) {
        if (c < '0' || c > '9') break;
        v = v * 10 + (c - '0');
    }
    return Time{std::chrono::seconds{v}};
}

/// The capabilities ircpp asks for when a server offers them.
constexpr std::array wanted_caps{
    std::string_view{"multi-prefix"}, std::string_view{"away-notify"}, std::string_view{"account-notify"},
    std::string_view{"extended-join"}, std::string_view{"server-time"}, std::string_view{"chghost"},
    std::string_view{"message-tags"}, std::string_view{"userhost-in-names"}, std::string_view{"invite-notify"},
    std::string_view{"cap-notify"},
    // the modern set: your messages come back from the server (with their ids),
    // history, deletes, read markers shared between clients, renames
    std::string_view{"batch"}, std::string_view{"echo-message"}, std::string_view{"account-tag"},
    std::string_view{"setname"}, std::string_view{"draft/chathistory"}, std::string_view{"chathistory"},
    std::string_view{"draft/read-marker"}, std::string_view{"draft/message-redaction"},
    std::string_view{"draft/channel-rename"}, std::string_view{"extended-monitor"},
};

inline constexpr std::string_view version_reply = "ircpp 0.1 - https://github.com/1ay1/ircpp";

}  // namespace

// ── public helpers ──────────────────────────────────────────────────────

std::vector<std::string> split_message(std::string_view text, std::size_t max_bytes) {
    std::vector<std::string> out;
    max_bytes = std::max<std::size_t>(max_bytes, 8);
    while (text.size() > max_bytes) {
        std::size_t cut = max_bytes;
        while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) --cut;   // not inside a character
        if (const auto sp = text.rfind(' ', cut); sp != std::string_view::npos && sp > max_bytes / 2) cut = sp;
        out.emplace_back(text.substr(0, cut));
        text.remove_prefix(cut);
        if (!text.empty() && text.front() == ' ') text.remove_prefix(1);
    }
    if (!text.empty() || out.empty()) out.emplace_back(text);
    return out;
}

std::optional<Time> parse_server_time(std::string_view s) {
    // YYYY-MM-DDThh:mm:ss[.sss]Z
    if (s.size() < 20 || s[4] != '-' || s[7] != '-' || s[10] != 'T' || s[13] != ':' || s[16] != ':') return std::nullopt;
    const auto num = [&](std::size_t at, std::size_t n) {
        int v = 0;
        for (std::size_t i = at; i < at + n; ++i) {
            if (s[i] < '0' || s[i] > '9') return -1;
            v = v * 10 + (s[i] - '0');
        }
        return v;
    };
    const int y = num(0, 4), mo = num(5, 2), d = num(8, 2), h = num(11, 2), mi = num(14, 2), se = num(17, 2);
    if (y < 0 || mo < 1 || d < 1 || h < 0 || mi < 0 || se < 0) return std::nullopt;
    using namespace std::chrono;
    const year_month_day ymd{year{y}, month{static_cast<unsigned>(mo)}, day{static_cast<unsigned>(d)}};
    if (!ymd.ok()) return std::nullopt;
    Time t = sys_days{ymd} + hours{h} + minutes{mi} + seconds{se};
    if (s.size() > 20 && s[19] == '.') {
        int ms = 0, digits = 0;
        for (std::size_t i = 20; i < s.size() && s[i] >= '0' && s[i] <= '9' && digits < 3; ++i, ++digits) ms = ms * 10 + (s[i] - '0');
        while (digits++ < 3) ms *= 10;
        t += milliseconds{ms};
    }
    return t;
}

std::string format_server_time(Time t) {
    using namespace std::chrono;
    const auto ms = duration_cast<milliseconds>(t.time_since_epoch()).count() % 1000;
    const std::time_t tt = Clock::to_time_t(t);
    std::tm tm{};
    gmtime_r(&tt, &tm);
    char buf[40];
    std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%S", &tm);
    return std::format("{}.{:03}Z", buf, ms < 0 ? 0 : ms);
}

std::string escape_tag(std::string_view v) {
    std::string out;
    for (const char c : v) {
        switch (c) {
            case ';': out += "\\:"; break;
            case ' ': out += "\\s"; break;
            case '\\': out += "\\\\"; break;
            case '\r': out += "\\r"; break;
            case '\n': out += "\\n"; break;
            default: out += c;
        }
    }
    return out;
}

// ── one incoming message ────────────────────────────────────────────────

struct Client::In {
    Server&             srv;
    const irc::Message& m;
    Time                at;
    Effects&            out;

    [[nodiscard]] bool from_me() const noexcept { return srv.isupport.casemap.equal(m.source.nick, srv.nick); }
    [[nodiscard]] bool is_me(std::string_view nick) const noexcept { return srv.isupport.casemap.equal(nick, srv.nick); }
};

void Client::send(In& in, std::string line) { in.out.push_back(fx::Send{in.srv.id, std::move(line)}); }

// ── construction and lookup ─────────────────────────────────────────────

Client::Client() : formats_(default_text_events()) {}

ServerId Client::add_network(NetworkConfig cfg) {
    const ServerId id{next_server_++};
    Server s;
    s.id = id;
    s.nick = cfg.nick;
    s.cfg = std::move(cfg);
    servers_.push_back(std::move(s));
    Server& srv = servers_.back();
    Session& tab = open(srv, Kind::server, srv.cfg.name);
    servers_.back().tab = tab.id;
    if (focused_ == SessionId{}) focused_ = tab.id;
    ++rev_;
    return id;
}

const Session* Client::session(SessionId id) const noexcept {
    const auto it = std::ranges::find(sessions_, id, &Session::id);
    return it == sessions_.end() ? nullptr : &*it;
}
Session* Client::session_mut(SessionId id) noexcept {
    const auto it = std::ranges::find(sessions_, id, &Session::id);
    return it == sessions_.end() ? nullptr : &*it;
}
const Server* Client::server(ServerId id) const noexcept {
    const auto it = std::ranges::find(servers_, id, &Server::id);
    return it == servers_.end() ? nullptr : &*it;
}
Server* Client::server(ServerId id) noexcept {
    const auto it = std::ranges::find(servers_, id, &Server::id);
    return it == servers_.end() ? nullptr : &*it;
}
const Session* Client::find(ServerId srv, std::string_view name) const noexcept {
    return const_cast<Client*>(this)->find_mut(srv, name);
}
Session* Client::find_mut(ServerId srv, std::string_view name) noexcept {
    const Server* s = server(srv);
    if (s == nullptr) return nullptr;
    for (Session& x : sessions_)
        if (x.server == srv && x.kind != Kind::server && s->isupport.casemap.equal(x.name, name)) return &x;
    return nullptr;
}

Session& Client::open(Server& srv, Kind kind, std::string_view name) {
    if (kind != Kind::server)
        if (Session* s = find_mut(srv.id, name)) return *s;
    Session s;
    s.id = SessionId{next_session_++};
    s.server = srv.id;
    s.kind = kind;
    s.name = name;
    // keep a server's sessions together, the server tab first
    auto at = sessions_.end();
    if (kind != Kind::server) {
        at = std::ranges::find_if(sessions_, [&](const Session& x) { return x.server == srv.id; });
        while (at != sessions_.end() && at->server == srv.id) ++at;
    }
    ++rev_;
    Session& made = *sessions_.insert(at, std::move(s));
    // a channel or query opened again starts with its last lines from the log,
    // unless the server is about to send what was said (chathistory)
    const bool server_history = fetch_history && (srv.has_cap("chathistory") || srv.has_cap("draft/chathistory"));
    if (kind != Kind::server && backlog && !server_history) {
        made.lines = backlog(srv, made, formats_);
        for (Line& l : made.lines) l.history = true;
        if (!made.lines.empty()) made.marker = made.lines.size();
    }
    return made;
}

Session& Client::server_tab(Server& srv) {
    if (Session* s = session_mut(srv.tab)) return *s;
    Session& s = open(srv, Kind::server, srv.cfg.name);
    srv.tab = s.id;
    return s;
}

Session& Client::front(Server& srv) {
    if (Session* s = session_mut(focused_); s != nullptr && s->server == srv.id) return *s;
    return server_tab(srv);
}

void Client::touch(Session& s) noexcept {
    ++s.rev;
    ++rev_;
}

// ── printing ────────────────────────────────────────────────────────────

void Client::print(Session& s, Ev ev, std::vector<std::string> args, Time at, Activity act, bool hilight) {
    const EventFormat& f = formats_[static_cast<std::size_t>(ev)];
    if (f.format.empty()) return;   // an emptied format silences the event
    if (!muted.empty() && std::ranges::contains(muted, ev)) return;
    const Server* srv = server(s.server);
    if (smart_filter > 0 && !history_ && srv != nullptr && smart_hidden(*srv, s, ev, args, at)) return;
    Line line{.at = at, .ev = ev, .text = format_event(f.format, args), .highlight = hilight};
    if (current_ != nullptr) {
        // what the message carried: its id, who, what it answers, a bot's mark
        if (const auto id = current_->tag("msgid")) line.msgid = *id;
        line.nick = current_->source.nick;
        if (const auto r = current_->tag("+draft/reply")) line.reply_to = *r;
        else if (const auto r2 = current_->tag("+reply")) line.reply_to = *r2;
        line.bot = current_->tag("bot").has_value() || current_->tag("draft/bot").has_value();
    }
    // who said it, also for what you send (no message is being handled then)
    if ((is_talk(ev) || is_action(ev)) && line.nick.empty() && !args.empty()) line.nick = irc::strip_irc(args[0]);
    if (is_meta(ev)) {
        // who it was about, and what changed, for a folded summary
        if (!args.empty()) line.nick = args[0];
        if ((ev == Ev::change_nick || ev == Ev::chan_mode) && args.size() > 1) line.arg = args[1];
        if (quiet_meta) act = Activity::none;
    }
    // the conversation's own level: muted never lights up, mentions-only
    // lights up for mentions
    switch (level(s)) {
        case Level::mute: act = Activity::none; break;
        case Level::mentions: if (!hilight) act = std::min(act, Activity::data); break;
        default: break;
    }
    if (history_) {
        // a CHATHISTORY batch: kept aside, merged in order when it ends
        line.history = true;
        s.history_buf.push_back(std::move(line));
        return;
    }
    s.lines.push_back(std::move(line));
    if (on_log && srv != nullptr) on_log(*srv, s, s.lines.back());
    if (s.lines.size() > scrollback) {
        const std::size_t drop = s.lines.size() - scrollback;
        s.lines.erase(s.lines.begin(), s.lines.begin() + static_cast<std::ptrdiff_t>(drop));
        s.first_line += drop;
    }
    if (s.id != focused_) {
        s.activity = std::max(s.activity, act);
        if (act >= Activity::message) ++s.unread;
        if (hilight && act != Activity::none) ++s.mentions;
    }
    touch(s);
}

void Client::print_server(Server& srv, std::string_view text, Time at) {
    print(server_tab(srv), Ev::server_text, {std::string{text}}, at);
}

bool Client::mentions(const Server& srv, std::string_view text) const {
    const auto word_at = [&](std::string_view w) {
        if (w.empty()) return false;
        const std::string hay = srv.isupport.casemap.lower(text), needle = srv.isupport.casemap.lower(w);
        const auto edge = [](char c) { return !(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '[' || c == ']' || c == '\\' || c == '`' || c == '^' || c == '{' || c == '}' || c == '|'); };
        for (std::size_t p = hay.find(needle); p != std::string::npos; p = hay.find(needle, p + 1)) {
            const bool l = p == 0 || edge(hay[p - 1]);
            const bool r = p + needle.size() == hay.size() || edge(hay[p + needle.size()]);
            if (l && r) return true;
        }
        return false;
    };
    return word_at(srv.nick) || std::ranges::any_of(highlight_words, word_at);
}

// ── members ─────────────────────────────────────────────────────────────

void Client::sort_members(const Server& srv, Session& s) const {
    const auto rank = [&](const Member& m) {
        return m.prefixes.empty() ? srv.isupport.prefix_symbols.size()
                                  : srv.isupport.rank_of_symbol(m.prefixes.front()).value_or(srv.isupport.prefix_symbols.size());
    };
    std::ranges::stable_sort(s.members, [&](const Member& a, const Member& b) {
        const auto ra = rank(a), rb = rank(b);
        if (ra != rb) return ra < rb;
        return srv.isupport.casemap.less(a.nick, b.nick);
    });
    ++s.members_rev;
}

Member* Client::member(Session& s, std::string_view nick, const Server& srv) noexcept {
    const auto it = std::ranges::find_if(s.members, [&](const Member& m) { return srv.isupport.casemap.equal(m.nick, nick); });
    return it == s.members.end() ? nullptr : &*it;
}

// ── networks ────────────────────────────────────────────────────────────

Effects Client::connect(ServerId id, Time now) {
    Server* srv = server(id);
    if (srv == nullptr) return {};
    Effects out;
    if (srv->state != LinkState::offline) out.push_back(fx::Disconnect{id});
    srv->state = LinkState::connecting;
    srv->retry_at.reset();
    srv->user_quit = false;
    srv->nick = srv->cfg.nick;
    srv->caps.clear();
    srv->offered_caps.clear();
    srv->isupport = {};
    ++srv->generation;
    print(server_tab(*srv), Ev::connecting, {srv->cfg.host, srv->cfg.tls ? "TLS" : "plain text", std::to_string(srv->cfg.port)}, now);
    out.push_back(fx::Connect{id, srv->cfg.host, srv->cfg.port, srv->cfg.tls, srv->cfg.verify_tls, srv->generation});
    return out;
}

Effects Client::disconnect(ServerId id, std::string_view reason, Time now) {
    Server* srv = server(id);
    if (srv == nullptr || srv->state == LinkState::offline) return {};
    Effects out;
    if (srv->state != LinkState::connecting)
        out.push_back(fx::Send{id, "QUIT :" + std::string{reason.empty() ? std::string_view{srv->cfg.quit_message} : reason}});
    out.push_back(fx::Disconnect{id});
    srv->user_quit = true;   // you asked for it: no reconnecting
    for (auto e : on_close(id, "you disconnected", now)) out.push_back(std::move(e));
    srv->retry_at.reset();
    srv->retries = 0;
    return out;
}

Effects Client::on_open(ServerId id, Time now) {
    Server* srv = server(id);
    if (srv == nullptr) return {};
    srv->state = LinkState::registering;
    srv->nick_tries = 0;
    print(server_tab(*srv), Ev::connected, {}, now);
    Effects out;
    out.push_back(fx::Send{id, "CAP LS 302"});
    if (!srv->cfg.password.empty()) out.push_back(fx::Send{id, "PASS " + srv->cfg.password});
    out.push_back(fx::Send{id, "NICK " + srv->nick});
    out.push_back(fx::Send{id, std::format("USER {} 0 * :{}", srv->cfg.user, srv->cfg.realname)});
    return out;
}

Effects Client::on_close(ServerId id, std::string_view reason, Time now) {
    Server* srv = server(id);
    if (srv == nullptr || srv->state == LinkState::offline) return {};
    srv->state = LinkState::offline;
    srv->ping_sent.reset();
    srv->left_at = now;
    srv->batches.clear();
    for (Session& s : sessions_) {
        if (s.server != id) continue;
        s.typing.clear();
        s.history_buf.clear();
        s.history_loading = false;
        if (s.kind == Kind::channel) {
            s.joined = false;
            s.members.clear();
            ++s.members_rev;
        }
        print(s, Ev::disconnected, {std::string{reason}}, now);
    }
    // dropped, not left: try again, waiting longer each time (2 s, 4 s ... 5 min,
    // with a little jitter so a netsplit's clients don't all come back at once)
    if (!srv->user_quit && auto_reconnect) {
        ++srv->retries;
        const int base = 1 << std::min(srv->retries, 8);   // 2 .. 256
        const int jitter = static_cast<int>((static_cast<unsigned>(srv->generation) * 2654435761u >> 28) % 3);
        const auto wait = std::chrono::seconds{std::min(base + jitter, 300)};
        srv->retry_at = now + wait;
        print(server_tab(*srv), Ev::server_text, {std::format("Reconnecting in {} seconds (try {}). /reconnect now, or /disconnect to stop.",
                                                              wait.count(), srv->retries)}, now);
    }
    return {};
}

void Client::focus(SessionId id) {
    if (Session* old = session_mut(focused_)) old->marker = old->line_count();
    focused_ = id;
    if (Session* s = session_mut(id)) {
        s->activity = Activity::none;
        s->unread = 0;
        s->mentions = 0;
        touch(*s);
        // read-marker: tell the server (and your other clients) it's read
        const Server* srv = server(s->server);
        if (srv != nullptr && srv->online() && srv->has_cap("draft/read-marker") && s->kind != Kind::server && !s->lines.empty())
            outbox_.push_back(fx::Send{srv->id, std::format("MARKREAD {} timestamp={}", s->name, format_server_time(s->lines.back().at))});
    }
    ++rev_;
}

void Client::clear(SessionId id) {
    if (Session* s = session_mut(id)) {
        s->first_line += s->lines.size();
        s->lines.clear();
        s->marker.reset();
        touch(*s);
    }
}

void Client::mark_read(SessionId id) {
    if (Session* s = session_mut(id)) {
        s->marker = s->line_count();
        touch(*s);
    }
}

// ── what the windows ask for ───────────────────────────────────────────────────────────────────

Effects Client::request_listing(ServerId id) {
    Server* srv = server(id);
    if (srv == nullptr || !srv->online()) return {};
    srv->listing_quiet = true;
    srv->listing.clear();
    srv->listing_open = true;
    ++srv->listing_rev;
    ++rev_;
    return {fx::Send{id, "LIST"}};
}

Effects Client::request_masks(SessionId sid, char mode) {
    Session* s = session_mut(sid);
    if (s == nullptr || s->kind != Kind::channel) return {};
    const Server* srv = server(s->server);
    if (srv == nullptr || !srv->online()) return {};
    ++s->masks_quiet;
    // an empty list has no entries to clear it: clear it now
    std::erase_if(s->masks, [&](const MaskEntry& e) { return e.mode == mode; });
    if (s->masks_open.find(mode) == std::string::npos) s->masks_open += mode;
    ++s->masks_rev;
    ++rev_;
    return {fx::Send{s->server, std::format("MODE {} +{}", s->name, mode)}};
}

Effects Client::add_friend(std::string_view nick) {
    if (nick.empty() || std::ranges::contains(friends, nick)) return {};
    friends.emplace_back(nick);
    Effects out;
    for (Server& srv : servers_) {
        friends_seen.push_back({std::string{nick}, srv.id, false, std::nullopt});
        if (srv.online() && srv.isupport.raw.contains("MONITOR")) out.push_back(fx::Send{srv.id, "MONITOR + " + std::string{nick}});
        else if (srv.online()) out.push_back(fx::Send{srv.id, "ISON " + std::string{nick}});
    }
    ++rev_;
    return out;
}

Effects Client::remove_friend(std::string_view nick) {
    if (std::erase(friends, std::string{nick}) == 0) return {};
    std::erase_if(friends_seen, [&](const FriendSeen& f) { return f.nick == nick; });
    Effects out;
    for (const Server& srv : servers_)
        if (srv.online() && srv.isupport.raw.contains("MONITOR")) out.push_back(fx::Send{srv.id, "MONITOR - " + std::string{nick}});
    ++rev_;
    return out;
}

/// Once registered: MONITOR the friends where the server can, else poll them
/// with ISON from tick().
void Client::watch_friends(Server& srv, Effects& out, Time now) {
    for (const std::string& f : friends)
        if (std::ranges::none_of(friends_seen, [&](const FriendSeen& x) { return x.nick == f && x.server == srv.id; }))
            friends_seen.push_back({f, srv.id, false, std::nullopt});
    if (friends.empty()) return;
    std::string list;
    for (const std::string& f : friends) list += (list.empty() ? "" : srv.isupport.raw.contains("MONITOR") ? "," : " ") + f;
    if (srv.isupport.raw.contains("MONITOR")) out.push_back(fx::Send{srv.id, "MONITOR + " + list});
    else {
        out.push_back(fx::Send{srv.id, "ISON " + list});
        srv.ison_sent = now;
    }
}

void Client::friend_state(Server& srv, std::string_view nick, bool online, Time at) {
    for (FriendSeen& f : friends_seen)
        if (f.server == srv.id && srv.isupport.casemap.equal(f.nick, nick)) {
            if (f.online != online)
                print(server_tab(srv), online ? Ev::notify_online : Ev::notify_offline, {f.nick, srv.cfg.name}, at, Activity::message);
            f.online = online;
            if (online) f.seen = at;
            ++rev_;
        }
}

bool Client::ignoring(const Server& srv, const irc::Source& who, unsigned what) const {
    if (who.nick.empty() || ignores.empty()) return false;
    const std::string me = srv.isupport.casemap.lower(std::format("{}!{}@{}", who.nick, who.user, who.host));
    bool drop = false;
    for (const Ignore& i : ignores) {
        if ((i.what & what) == 0 || !glob(srv.isupport.casemap.lower(full_mask(i.mask)), me)) continue;
        if (i.what & Ignore::unignore) return false;   // an exception wins
        drop = true;
    }
    return drop;
}

void Client::grab(std::string_view text) {
    if (!grab_urls) return;
    for (std::string& u : find_urls(text)) {
        std::erase(urls, u);   // a repeated link moves to the end
        urls.push_back(std::move(u));
    }
    if (urls.size() > max_urls) urls.erase(urls.begin(), urls.begin() + static_cast<std::ptrdiff_t>(urls.size() - max_urls));
}

void Client::log_mention(const Server& srv, std::string_view where, std::string_view who, std::string_view text, Time at) {
    mention_log.push_back({at, srv.cfg.name, std::string{where}, std::string{who}, std::string{text}});
    if (mention_log.size() > max_mentions) mention_log.erase(mention_log.begin());
    ++rev_;
}

// ── what people used to write scripts for ───────────────────────────────

std::string Client::level_key(std::string_view network, std::string_view name) {
    return lower_ascii(network) + "/" + lower_ascii(name);
}

Level Client::level(const Session& s) const {
    if (levels.empty() || s.kind == Kind::server) return Level::usual;
    const Server* srv = server(s.server);
    if (srv == nullptr) return Level::usual;
    const std::string key = level_key(srv->cfg.name, s.name);
    for (const auto& [k, v] : levels) if (k == key) return v;
    return Level::usual;
}

Effects Client::user_active(Time now) {
    Effects out;
    if (now > last_active_) last_active_ = now;
    for (Server& srv : servers_)
        if (srv.auto_away) {
            srv.auto_away = false;
            if (srv.online()) out.push_back(fx::Send{srv.id, "AWAY"});
        }
    return out;
}

const Client::Seen* Client::last_seen(ServerId id, std::string_view nick) const {
    const Server* srv = server(id);
    if (srv == nullptr) return nullptr;
    const auto it = seen_.find(std::format("{} {}", static_cast<std::uint32_t>(id), srv->isupport.casemap.lower(nick)));
    return it == seen_.end() ? nullptr : &it->second;
}

void Client::saw(const Server& srv, std::string_view nick, std::string what, Time at) {
    if (nick.empty() || history_) return;
    if (seen_.size() > 20000) seen_.clear();   // a crude bound: a busy day on a big network
    seen_[std::format("{} {}", static_cast<std::uint32_t>(srv.id), srv.isupport.casemap.lower(nick))] = {at, std::move(what)};
}

void Client::spoke(const Server& srv, std::string_view chan, std::string_view nick, Time at) {
    if (spoke_.size() > 20000)
        std::erase_if(spoke_, [&](const auto& kv) { return at - kv.second > std::chrono::minutes{std::max(smart_filter, 60)}; });
    spoke_[std::format("{} {} {}", static_cast<std::uint32_t>(srv.id), srv.isupport.casemap.lower(chan), srv.isupport.casemap.lower(nick))] = at;
}

/// The smart filter: someone coming, going or renaming is only news if they
/// talked lately (a channel's own idlers and netsplits stay quiet).
bool Client::smart_hidden(const Server& srv, const Session& s, Ev ev, const std::vector<std::string>& args, Time at) const {
    if (s.kind != Kind::channel || args.empty()) return false;
    if (ev != Ev::join && ev != Ev::part && ev != Ev::part_reason && ev != Ev::quit && ev != Ev::change_nick) return false;
    const std::string nick = irc::strip_irc(args[0]);
    const auto talked = [&](std::string_view who) {
        const auto it = spoke_.find(std::format("{} {} {}", static_cast<std::uint32_t>(srv.id), srv.isupport.casemap.lower(s.name),
                                                srv.isupport.casemap.lower(who)));
        return it != spoke_.end() && at - it->second <= std::chrono::minutes{smart_filter};
    };
    return !talked(nick);
}

bool Client::hidden_text(std::string_view text) const {
    if (hide_containing.empty()) return false;
    if (hide_key_ != hide_containing) {
        hide_key_ = hide_containing;
        hide_re_.clear();
        for (const std::string& h : hide_containing) {
            const bool re = h.size() > 2 && h.front() == '/' && h.back() == '/';
            std::string pat = re ? h.substr(1, h.size() - 2) : std::string{};
            if (!re)   // a plain word or phrase, case blind
                for (const char c : h) {
                    if (std::string_view{"\\^$.|?*+()[]{}"}.find(c) != std::string_view::npos) pat += '\\';
                    pat += c;
                }
            try {
                hide_re_.emplace_back(pat, std::regex::icase | std::regex::ECMAScript | std::regex::optimize);
            } catch (const std::regex_error&) {}
        }
    }
    const std::string plain = irc::strip_irc(text);
    return std::ranges::any_of(hide_re_, [&](const std::regex& r) { return std::regex_search(plain, r); });
}

bool Client::never_highlights(const Server& srv, std::string_view nick) const {
    return std::ranges::any_of(no_highlight_from, [&](const std::string& n) { return srv.isupport.casemap.equal(n, nick); });
}

/// The end of the MOTD: registration is really done, ISUPPORT is known, so
/// friends (and the nick you couldn't have) are watched the best way the
/// server offers.
void Client::after_motd(Server& srv, Effects& out, Time now) {
    if (srv.watched) return;
    srv.watched = true;
    watch_friends(srv, out, now);
    if (!srv.want_nick.empty() && srv.isupport.raw.contains("MONITOR"))
        out.push_back(fx::Send{srv.id, "MONITOR + " + srv.want_nick});
}

void Client::answer_ctcp_request(In& in, std::string_view command, std::string_view args) {
    const std::string& nick = in.m.source.nick;
    // your own answers first: they may replace the built-in ones
    for (const auto& [req, cmd] : ctcp_replies) {
        if (lower_ascii(req) != lower_ascii(command) || cmd.empty()) continue;
        std::string line;
        for (std::size_t i = 0; i < cmd.size(); ++i) {
            if (cmd[i] == '%' && i + 1 < cmd.size()) {
                const char k = cmd[++i];
                if (k == 's') line += nick;
                else if (k == 'd') line += std::string{command} + (args.empty() ? "" : " " + std::string{args});
                else if (k == 't') line += when(in.at);
                else if (k == '%') line += '%';
                else { line += '%'; line += k; }
            } else line += cmd[i];
        }
        internal_ = true;
        for (auto e : input(in.srv.tab, line.starts_with('/') ? line : "/" + line, in.at)) in.out.push_back(std::move(e));
        internal_ = false;
        return;
    }
    if (!answer_ctcp) return;
    const auto reply = [&](std::string_view what, std::string_view text) {
        send(in, std::format("NOTICE {} :{}", nick, irc::make_ctcp(what, text)));
    };
    if (command == "VERSION") reply("VERSION", version_text.empty() ? version_reply : std::string_view{version_text});
    else if (command == "PING") reply("PING", args);
    else if (command == "TIME") reply("TIME", when(Clock::now()));
    else if (command == "CLIENTINFO") reply("CLIENTINFO", "ACTION CLIENTINFO PING TIME VERSION");
}

Effects Client::close(SessionId id, Time now) {
    Session* s = session_mut(id);
    if (s == nullptr) return {};
    Effects out;
    Server* srv = server(s->server);
    const ServerId owner = s->server;
    if (s->kind == Kind::server) {
        if (srv != nullptr) out = disconnect(srv->id, {}, now);
        std::erase_if(sessions_, [&](const Session& x) { return x.server == owner; });
        std::erase_if(servers_, [&](const Server& x) { return x.id == owner; });
    } else {
        if (s->kind == Kind::channel && s->joined && srv != nullptr && srv->online())
            out.push_back(fx::Send{srv->id, "PART " + s->name});
        std::erase_if(sessions_, [&](const Session& x) { return x.id == id; });
    }
    if (focused_ == id || session(focused_) == nullptr) {
        focused_ = sessions_.empty() ? SessionId{} : sessions_.front().id;
        out.push_back(fx::Focus{focused_});
    }
    ++rev_;
    return out;
}

Effects Client::tick(Time now) {
    Effects out = std::move(outbox_);
    outbox_.clear();
    // dropped connections whose wait is over
    for (Server& srv : servers_)
        if (srv.state == LinkState::offline && srv.retry_at && now >= *srv.retry_at)
            for (auto e : connect(srv.id, now)) out.push_back(std::move(e));
    // typing notices expire
    for (Session& s : sessions_)
        if (std::erase_if(s.typing, [&](const auto& t) { return t.second <= now; }) > 0) touch(s);
    // auto-away: gone long enough, on every network you're on (and not away already)
    if (last_active_ == Time{}) last_active_ = now;
    const bool idle = away_after.count() > 0 && now - last_active_ >= away_after;
    for (Server& srv : servers_) {
        if (!srv.online()) continue;
        if (idle && !srv.away && !srv.auto_away) {
            srv.auto_away = true;
            srv.away_reason = away_message;
            out.push_back(fx::Send{srv.id, "AWAY :" + (away_message.empty() ? std::string{"away"} : away_message)});
        }
        // kicked a while ago: back in
        for (auto it = srv.rejoins.begin(); it != srv.rejoins.end();)
            if (now >= it->second) { out.push_back(fx::Send{srv.id, it->first}); it = srv.rejoins.erase(it); }
            else ++it;
        // a server that never ended its MOTD: watch friends anyway
        if (!srv.watched && srv.registered_at && now - *srv.registered_at > std::chrono::seconds{15}) after_motd(srv, out, now);
    }
    for (Server& srv : servers_) {
        if (!srv.online()) continue;
        if (srv.ping_sent && now - *srv.ping_sent > lag_interval * 4) {
            // no answer to four probes' worth of time: the link is dead
            out.push_back(fx::Disconnect{srv.id});
            for (auto e : on_close(srv.id, "ping timeout", now)) out.push_back(std::move(e));
            continue;
        }
        if (!srv.ping_sent && (srv.lag.count() >= 0)) {
            srv.ping_sent = now;
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
            out.push_back(fx::Send{srv.id, std::format("PING :LAG{}", ms)});
        }
        // friends (and the nick you want back), where the server can't MONITOR: ask once a minute
        if ((!friends.empty() || !srv.want_nick.empty()) && !srv.isupport.raw.contains("MONITOR") &&
            (!srv.ison_sent || now - *srv.ison_sent > std::chrono::seconds{60})) {
            std::string list;
            for (const std::string& f : friends) list += (list.empty() ? "" : " ") + f;
            if (!srv.want_nick.empty()) list += (list.empty() ? "" : " ") + srv.want_nick;
            srv.ison_sent = now;
            out.push_back(fx::Send{srv.id, "ISON " + list});
        }
    }
    return out;
}

// ── the socket: one line ────────────────────────────────────────────────

Effects Client::on_line(ServerId id, std::string_view raw, Time now) {
    Server* srv = server(id);
    if (srv == nullptr) return {};
    const auto parsed = irc::parse(raw);
    if (!parsed) return {};
    const irc::Message& m = *parsed;
    Time at = now;
    if (const auto t = m.tag("time"))
        if (const auto st = parse_server_time(*t)) at = *st;

    Effects out;
    In in{*srv, m, at, out};
    if (const auto n = m.numeric()) {
        on_numeric(in, *n);
        return out;
    }
    // the lines this message prints carry its tags; a chathistory batch's
    // messages are kept aside for merging, and don't notify
    current_ = &m;
    history_ = false;
    if (const auto ref = m.tag("batch"))
        for (const auto& [r, what] : srv->batches)
            if (r == *ref && (what.starts_with("chathistory ") || what.starts_with("draft/chathistory "))) history_ = true;
    struct Done { Client& c; ~Done() { c.current_ = nullptr; c.history_ = false; } } done{*this};
    static constexpr std::array<std::pair<std::string_view, Handler>, 30> handlers{{
        {"PRIVMSG", &Client::on_privmsg}, {"NOTICE", &Client::on_notice},   {"JOIN", &Client::on_join},
        {"PART", &Client::on_part},       {"QUIT", &Client::on_quit},       {"KICK", &Client::on_kick},
        {"NICK", &Client::on_nick},       {"TOPIC", &Client::on_topic},     {"MODE", &Client::on_mode},
        {"PING", &Client::on_ping},       {"PONG", &Client::on_pong},       {"CAP", &Client::on_cap},
        {"AUTHENTICATE", &Client::on_authenticate}, {"AWAY", &Client::on_away}, {"ACCOUNT", &Client::on_account},
        {"CHGHOST", &Client::on_chghost}, {"INVITE", &Client::on_invite},   {"ERROR", &Client::on_error},
        {"WALLOPS", &Client::on_notice},  {"BATCH", &Client::on_batch},     {"TAGMSG", &Client::on_tagmsg},
        {"REDACT", &Client::on_redact},   {"MARKREAD", &Client::on_markread}, {"SETNAME", &Client::on_setname},
        {"RENAME", &Client::on_rename},   {"FAIL", &Client::on_standard_reply}, {"WARN", &Client::on_standard_reply},
        {"NOTE", &Client::on_standard_reply}, {"CHATHISTORY", &Client::on_chathistory},
    }};
    if (const auto h = std::ranges::find(handlers, std::string_view{m.command}, &std::pair<std::string_view, Handler>::first);
        h != handlers.end())
        (this->*(h->second))(in);
    else
        print_server(*srv, std::format("{} {}", m.command, join_params(m, 0)), at);
    if (history_) std::erase_if(out, [](const Effect& e) { return std::holds_alternative<fx::Notify>(e); });
    return out;
}

// ── registration ────────────────────────────────────────────────────────

void Client::on_cap(In& in) {
    const std::string_view sub = in.m.param(1);
    if (sub == "LS" || sub == "NEW") {
        const bool more = in.m.params.size() > 3 && in.m.param(2) == "*";
        for (auto c : std::views::split(in.m.trailing(), ' ')) {
            std::string_view cap{c.begin(), c.end()};
            if (cap.empty()) continue;
            // STS: a server that wants TLS says so; on a plain connection, go back on its secure port
            if (cap.starts_with("sts=") && !in.srv.cfg.tls) {
                const std::string_view v = cap.substr(4);
                if (const auto p = v.find("port="); p != std::string_view::npos) {
                    std::uint16_t port = 0;
                    const std::string_view digits = v.substr(p + 5);
                    std::from_chars(digits.data(), digits.data() + digits.size(), port);
                    if (port != 0) {
                        in.srv.cfg.tls = true;
                        in.srv.cfg.port = port;
                        print(server_tab(in.srv), Ev::server_text,
                              {std::format("This server only takes secure connections (STS): reconnecting with TLS on port {}", port)}, in.at);
                        in.out.push_back(fx::Disconnect{in.srv.id});
                        for (auto e : on_close(in.srv.id, "switching to TLS", in.at)) in.out.push_back(std::move(e));
                        for (auto e : connect(in.srv.id, in.at)) in.out.push_back(std::move(e));
                        in.srv.offered_caps.clear();
                        return;
                    }
                }
            }
            in.srv.offered_caps.emplace_back(cap.substr(0, cap.find('=')));
        }
        if (more) return;
        std::string req;
        for (const std::string& c : in.srv.offered_caps) {
            const bool sasl = c == "sasl" && !in.srv.cfg.sasl_user.empty() && in.srv.state == LinkState::registering;
            if (std::ranges::contains(wanted_caps, std::string_view{c}) || sasl) {
                if (in.srv.has_cap(c)) continue;
                if (!req.empty()) req += ' ';
                req += c;
            }
        }
        in.srv.offered_caps.clear();
        if (!req.empty()) send(in, "CAP REQ :" + req);
        else if (sub == "LS") send(in, "CAP END");
    } else if (sub == "ACK") {
        bool sasl = false;
        for (auto c : std::views::split(in.m.trailing(), ' ')) {
            std::string_view cap{c.begin(), c.end()};
            if (cap.empty()) continue;
            if (cap.front() == '-') { std::erase(in.srv.caps, std::string{cap.substr(1)}); continue; }
            in.srv.caps.emplace_back(cap);
            sasl = sasl || cap == "sasl";
        }
        print(server_tab(in.srv), Ev::cap_list, {in.srv.name, std::string{in.m.trailing()}}, in.at);
        if (in.srv.state != LinkState::registering) return;
        if (sasl) send(in, "AUTHENTICATE PLAIN");
        else send(in, "CAP END");
    } else if (sub == "NAK") {
        if (in.srv.state == LinkState::registering) send(in, "CAP END");
    } else if (sub == "DEL") {
        for (auto c : std::views::split(in.m.trailing(), ' ')) std::erase(in.srv.caps, std::string{std::string_view{c.begin(), c.end()}});
    }
}

void Client::on_authenticate(In& in) {
    if (in.m.param(0) != "+") return;
    const auto& c = in.srv.cfg;
    std::string blob = c.sasl_user;
    ((blob += '\0') += c.sasl_user) += '\0';
    blob += c.sasl_password;
    send(in, "AUTHENTICATE " + base64(blob));
}

void Client::registered(In& in) {
    Server& srv = in.srv;
    srv.state = LinkState::online;
    srv.retries = 0;   // in: the next drop starts the backoff over
    srv.nick = in.m.param(0);
    srv.name = in.m.source.nick;
    srv.ping_sent.reset();
    srv.registered_at = in.at;
    srv.watched = false;
    srv.auto_away = false;
    srv.away_replied.clear();
    // in under another nick: watch for yours to free up
    srv.want_nick = regain_nick && !srv.cfg.nick.empty() && !srv.isupport.casemap.equal(srv.nick, srv.cfg.nick) ? srv.cfg.nick : std::string{};
    print_server(srv, in.m.trailing(), in.at);
    // friends are watched at the end of the MOTD (ISUPPORT says MONITOR by then)
    // private conversations with something new since we left (soju, Ergo): open and fetch them
    if (fetch_history && (srv.has_cap("chathistory") || srv.has_cap("draft/chathistory")) && srv.has_cap("batch")) {
        const Time since = srv.left_at.value_or(in.at - std::chrono::hours{24});
        send(in, std::format("CHATHISTORY TARGETS timestamp={} timestamp={} 50", format_server_time(since), format_server_time(in.at)));
    }
    {
        internal_ = true;   // not you typing: no "back from away"
        for (const std::string& cmd : srv.cfg.commands)
            for (auto e : input(srv.tab, cmd.starts_with('/') ? cmd : "/" + cmd, in.at)) in.out.push_back(std::move(e));
        internal_ = false;
    }
    // autojoin: channels with keys first, as JOIN wants them paired
    std::vector<std::pair<std::string, std::string>> chans;
    for (const std::string& a : srv.cfg.autojoin) {
        const auto [name, key] = word(a);
        if (!name.empty()) chans.emplace_back(name, key);
    }
    // rejoin what was open before a reconnect
    for (const Session& s : sessions_)
        if (s.server == srv.id && s.kind == Kind::channel &&
            std::ranges::none_of(chans, [&](const auto& c) { return srv.isupport.casemap.equal(c.first, s.name); }))
            chans.emplace_back(s.name, std::string{});
    std::ranges::stable_partition(chans, [](const auto& c) { return !c.second.empty(); });
    if (!chans.empty()) {
        std::string names, keys;
        for (const auto& [n, k] : chans) {
            if (!names.empty()) names += ',';
            names += n;
            if (!k.empty()) { if (!keys.empty()) keys += ','; keys += k; }
        }
        send(in, "JOIN " + names + (keys.empty() ? "" : " " + keys));
    }
}

void Client::on_ping(In& in) { send(in, "PONG :" + std::string{in.m.trailing()}); }

void Client::on_pong(In& in) {
    const std::string_view tok = in.m.trailing();
    if (!tok.starts_with("LAG") || !in.srv.ping_sent) return;
    in.srv.lag = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - *in.srv.ping_sent);
    in.srv.ping_sent.reset();
    ++rev_;
}

// ── messages ────────────────────────────────────────────────────────────

void Client::on_privmsg(In& in) {
    Server& srv = in.srv;
    std::string_view target = in.m.param(0);
    const std::string_view text = in.m.trailing();
    const std::string& nick = in.m.source.nick;
    // STATUSMSG: "@#chan" reaches the channel's ops
    while (!target.empty() && srv.isupport.prefix_symbols.find(target.front()) != std::string::npos &&
           target.size() > 1 && srv.isupport.is_channel(target.substr(1)))
        target.remove_prefix(1);
    const bool to_channel = srv.isupport.is_channel(target);

    if (!in.from_me()) {
        const bool is_ctcp = text.starts_with('\x01') && !text.starts_with("\x01" "ACTION");
        const unsigned what = is_ctcp ? Ignore::ctcp : to_channel ? Ignore::channel : Ignore::priv;
        if (ignoring(srv, in.m.source, what)) {
            ++(is_ctcp ? ignored.ctcp : to_channel ? ignored.channel : ignored.priv);
            ++rev_;
            return;
        }
        // the filters: words you never want to read
        if (!is_ctcp && hidden_text(text)) { ++rev_; return; }
        grab(text);
        if (to_channel) spoke(srv, target, nick, in.at);
        saw(srv, nick, to_channel ? std::format("talking in {}", target) : std::string{"talking to you"}, in.at);
    }
    // others' colours, unless you want them
    const auto clean = [&](std::string_view t) { return strip_colors && !in.from_me() ? irc::strip_irc(t) : std::string{t}; };
    // whether a highlight here asks for you, and a plain message too (the tab's level)
    const auto loud = [&](const Session& s, bool hl) {
        const Level lv = level(s);
        return !history_ && lv != Level::mute && (hl || lv == Level::all);
    };

    if (const auto ctcp = irc::parse_ctcp(text)) {
        if (ctcp->command == "ACTION") {
            const std::string act = clean(ctcp->args);
            if (to_channel) {
                Session& s = open(srv, Kind::channel, target);
                const bool hl = !in.from_me() && !never_highlights(srv, nick) && mentions(srv, act);
                const Member* mb = member(s, nick, srv);
                print(s, in.from_me() ? Ev::your_action : hl ? Ev::chan_action_hilight : Ev::chan_action,
                      {in.from_me() || hl ? nick : shown_nick(nick), act, mb && mb->top() ? std::string(1, mb->top()) : ""}, in.at,
                      hl ? Activity::highlight : Activity::message, hl);
                if (!in.from_me() && loud(s, hl)) in.out.push_back(fx::Notify{std::format("{} on {}", nick, target), "* " + nick + " " + act});
                if (hl && !history_) log_mention(srv, target, nick, "* " + nick + " " + act, in.at);
            } else {
                Session& q = open(srv, Kind::query, in.from_me() ? target : std::string_view{nick});
                print(q, in.from_me() ? Ev::your_action : Ev::private_action, {in.from_me() ? nick : shown_nick(nick), act},
                      in.at, Activity::highlight, !in.from_me());
            }
            return;
        }
        if (in.from_me()) return;
        // answer the well-known requests (and your own), quietly report them all
        answer_ctcp_request(in, ctcp->command, ctcp->args);
        print(front(srv), Ev::ctcp_generic, {ctcp->command, nick}, in.at);
        return;
    }

    const std::string body = clean(text);
    if (to_channel) {
        Session& s = open(srv, Kind::channel, target);
        const bool me = in.from_me();
        const bool hl = !me && !never_highlights(srv, nick) && mentions(srv, body);
        const Member* mb = member(s, nick, srv);
        const std::string mode = mb && mb->top() ? std::string(1, mb->top()) : "";
        print(s, me ? Ev::your_message : hl ? Ev::chan_msg_hilight : Ev::chan_message,
              {me || hl ? nick : shown_nick(nick), body, mode},
              in.at, hl ? Activity::highlight : Activity::message, hl);
        if (!me && loud(s, hl)) in.out.push_back(fx::Notify{std::format("{} on {}", nick, target), body});
        if (hl && !history_) log_mention(srv, target, nick, body, in.at);
    } else if (in.from_me()) {
        Session& q = open(srv, Kind::query, target);   // a message we sent from elsewhere
        print(q, Ev::your_message, {nick, body, ""}, in.at);
    } else {
        Session& q = open(srv, Kind::query, nick);
        print(q, Ev::private_message, {shown_nick(nick), body}, in.at, Activity::highlight, !history_);
        if (loud(q, true)) in.out.push_back(fx::Notify{nick, body});
        if (!history_) log_mention(srv, nick, nick, body, in.at);
        // away: say so, once to each person, until you're back
        if (away_reply && srv.away && !history_ && !never_highlights(srv, nick)) {
            const std::string who = srv.isupport.casemap.lower(nick);
            if (!std::ranges::contains(srv.away_replied, who)) {
                srv.away_replied.push_back(who);
                send(in, std::format("NOTICE {} :I'm away{}{} (automatic reply)", nick, srv.away_reason.empty() ? "" : ": ",
                                     srv.away_reason));
            }
        }
    }
    // a message ends its sender's typing
    if (Session* s = find_mut(srv.id, to_channel ? target : std::string_view{in.from_me() ? target : std::string_view{nick}}))
        std::erase_if(s->typing, [&](const auto& t) { return srv.isupport.casemap.equal(t.first, nick); });
}

void Client::on_notice(In& in) {
    Server& srv = in.srv;
    const std::string_view target = in.m.param(0);
    const std::string_view text = in.m.trailing();
    const std::string& from = in.m.source.nick;
    if (in.m.command == "WALLOPS") { print(server_tab(srv), Ev::notice, {from + "/wallops", std::string{text}}, in.at); return; }
    if (from.empty() || in.m.source.is_server() || srv.state != LinkState::online) {
        print(server_tab(srv), Ev::server_text, {std::string{text}}, in.at);
        return;
    }
    if (ignoring(srv, in.m.source, irc::parse_ctcp(text) ? Ignore::ctcp : Ignore::notice)) {
        ++(irc::parse_ctcp(text) ? ignored.ctcp : ignored.notice);
        ++rev_;
        return;
    }
    if (!irc::parse_ctcp(text) && hidden_text(text)) { ++rev_; return; }
    const std::string body_s = strip_colors ? irc::strip_irc(text) : std::string{text};
    grab(text);
    if (const auto ctcp = irc::parse_ctcp(text)) {
        print(front(srv), Ev::generic, {"\x03" "26--\x0f", std::format("CTCP {} reply from {}: {}", ctcp->command, from, ctcp->args)}, in.at);
        return;
    }
    if (srv.isupport.is_channel(target)) {
        if (Session* s = find_mut(srv.id, target)) print(*s, Ev::chan_notice, {from, std::string{target}, body_s}, in.at, Activity::message);
        return;
    }
    // a private notice: where you are looking (or its query, if one is open)
    Session* q = find_mut(srv.id, from);
    print(q ? *q : front(srv), Ev::notice, {from, body_s}, in.at, Activity::message);
}

void Client::on_join(In& in) {
    Server& srv = in.srv;
    const std::string chan{in.m.param(0)};
    const std::string& nick = in.m.source.nick;
    if (in.from_me()) {
        Session& s = open(srv, Kind::channel, chan);
        // what to fetch: what was said since the last line we have, else the latest
        const std::string how = s.lines.empty() ? std::string{"LATEST * 100"}
                                                : std::format("AFTER timestamp={} 100", format_server_time(s.lines.back().at));
        s.joined = true;
        s.members.clear();
        s.names_open = false;
        ++s.members_rev;
        print(s, Ev::you_joined, {nick, chan, in.m.source.userhost()}, in.at, Activity::none);
        in.out.push_back(fx::Focus{s.id});
        if (fetch_history && !history_)
            for (auto e : request_history(srv, s, how)) in.out.push_back(std::move(e));
        return;
    }
    Session* s = find_mut(srv.id, chan);
    if (s == nullptr) return;
    if (member(*s, nick, srv) == nullptr) {
        Member mb{.nick = nick, .user = in.m.source.user, .host = in.m.source.host};
        if (in.m.params.size() >= 3) {   // extended-join: account and real name
            if (in.m.param(1) != "*") mb.account = in.m.param(1);
            mb.realname = in.m.param(2);
        }
        s->members.push_back(std::move(mb));
        sort_members(srv, *s);
    }
    saw(srv, nick, "joining " + chan, in.at);
    print(*s, Ev::join, {nick, chan, in.m.source.userhost(), std::string{in.m.param(1)}}, in.at);
}

void Client::on_part(In& in) {
    Server& srv = in.srv;
    const std::string chan{in.m.param(0)};
    Session* s = find_mut(srv.id, chan);
    if (s == nullptr) return;
    const std::string reason = in.m.params.size() > 1 ? std::string{in.m.param(1)} : std::string{};
    if (in.from_me()) {
        s->joined = false;
        s->members.clear();
        ++s->members_rev;
        print(*s, Ev::you_parted, {in.m.source.nick, in.m.source.userhost(), chan}, in.at);
        return;
    }
    std::erase_if(s->members, [&](const Member& m) { return srv.isupport.casemap.equal(m.nick, in.m.source.nick); });
    ++s->members_rev;
    saw(srv, in.m.source.nick, reason.empty() ? "leaving " + chan : std::format("leaving {} ({})", chan, reason), in.at);
    if (reason.empty()) print(*s, Ev::part, {in.m.source.nick, in.m.source.userhost(), chan}, in.at);
    else print(*s, Ev::part_reason, {in.m.source.nick, in.m.source.userhost(), chan, reason}, in.at);
}

void Client::on_quit(In& in) {
    Server& srv = in.srv;
    const std::string& nick = in.m.source.nick;
    const std::string reason{in.m.trailing()};
    saw(srv, nick, reason.empty() ? std::string{"quitting"} : std::format("quitting ({})", reason), in.at);
    // the nick you wanted is free
    if (!srv.want_nick.empty() && srv.isupport.casemap.equal(nick, srv.want_nick)) send(in, "NICK " + srv.want_nick);
    for (Session& s : sessions_) {
        if (s.server != srv.id) continue;
        const bool was_here = std::erase_if(s.members, [&](const Member& m) { return srv.isupport.casemap.equal(m.nick, nick); }) > 0;
        if (was_here) ++s.members_rev;
        if (was_here || (s.kind == Kind::query && srv.isupport.casemap.equal(s.name, nick)))
            print(s, Ev::quit, {nick, reason, in.m.source.userhost()}, in.at);
    }
}

void Client::on_kick(In& in) {
    Server& srv = in.srv;
    const std::string chan{in.m.param(0)}, victim{in.m.param(1)};
    const std::string reason = in.m.params.size() > 2 ? std::string{in.m.param(2)} : std::string{};
    Session* s = find_mut(srv.id, chan);
    if (s == nullptr) return;
    if (in.is_me(victim)) {
        s->joined = false;
        s->members.clear();
        ++s->members_rev;
        print(*s, Ev::you_kicked, {victim, victim, chan, in.m.source.nick, reason}, in.at, Activity::highlight, true);
        // back in, at once or after a pause (with the channel's key, if you keep one)
        if (rejoin_after >= 0) {
            std::string key;
            for (const std::string& a : srv.cfg.autojoin)
                if (const auto [n, k] = word(a); srv.isupport.casemap.equal(n, chan)) key = k;
            const std::string join = key.empty() ? "JOIN " + chan : std::format("JOIN {} {}", chan, key);
            if (rejoin_after == 0) send(in, join);
            else srv.rejoins.emplace_back(join, in.at + std::chrono::seconds{rejoin_after});
        }
        return;
    }
    std::erase_if(s->members, [&](const Member& m) { return srv.isupport.casemap.equal(m.nick, victim); });
    ++s->members_rev;
    print(*s, Ev::kick, {in.m.source.nick, victim, chan, reason}, in.at);
}

void Client::on_nick(In& in) {
    Server& srv = in.srv;
    const std::string old = in.m.source.nick, now{in.m.param(0)};
    const bool me = in.from_me();
    if (me) {
        srv.nick = now;
        print(server_tab(srv), Ev::your_nick_change, {old, now}, in.at);
        // got the one we wanted: stop watching for it
        if (!srv.want_nick.empty() && srv.isupport.casemap.equal(now, srv.want_nick)) {
            if (srv.isupport.raw.contains("MONITOR") && !std::ranges::any_of(friends, [&](const std::string& f) { return srv.isupport.casemap.equal(f, now); }))
                send(in, "MONITOR - " + srv.want_nick);
            srv.want_nick.clear();
        }
    } else {
        saw(srv, old, "changing nick to " + now, in.at);
        saw(srv, now, "changing nick from " + old, in.at);
        if (!srv.want_nick.empty() && srv.isupport.casemap.equal(old, srv.want_nick)) send(in, "NICK " + srv.want_nick);
        // the smart filter follows a nick change
        const std::string head = std::format("{} ", static_cast<std::uint32_t>(srv.id)), suffix = " " + srv.isupport.casemap.lower(old);
        std::vector<std::pair<std::string, Time>> moved;
        for (const auto& [k, t] : spoke_)
            if (k.starts_with(head) && k.ends_with(suffix)) moved.emplace_back(k.substr(0, k.size() - suffix.size()), t);
        for (const auto& [k, t] : moved) spoke_[k + " " + srv.isupport.casemap.lower(now)] = t;
    }
    for (Session& s : sessions_) {
        if (s.server != srv.id) continue;
        if (Member* m = member(s, old, srv)) {
            m->nick = now;
            sort_members(srv, s);
            print(s, me ? Ev::your_nick_change : Ev::change_nick, {old, now}, in.at);
        } else if (s.kind == Kind::query && srv.isupport.casemap.equal(s.name, old)) {
            s.name = now;
            print(s, Ev::change_nick, {old, now}, in.at);
        }
    }
}

void Client::on_topic(In& in) {
    Session* s = find_mut(in.srv.id, in.m.param(0));
    if (s == nullptr) return;
    s->topic = in.m.trailing();
    s->topic_by = in.m.source.nick;
    s->topic_at = in.at;
    print(*s, Ev::topic_change, {in.m.source.nick, s->topic, s->name}, in.at);
}

void Client::on_mode(In& in) {
    Server& srv = in.srv;
    const std::string_view target = in.m.param(0);
    const std::string desc = join_params(in.m, 1);
    if (!srv.isupport.is_channel(target)) {
        print(server_tab(srv), Ev::raw_modes, {in.m.source.nick, desc}, in.at);
        return;
    }
    Session* s = find_mut(srv.id, target);
    if (s == nullptr) return;
    const auto args = std::span{in.m.params}.subspan(std::min<std::size_t>(2, in.m.params.size()));
    bool members_changed = false;
    for (const irc::ModeChange& c : irc::parse_modes(srv.isupport, in.m.param(1), args)) {
        switch (srv.isupport.kind_of(c.mode)) {
            case irc::ModeKind::prefix: {
                Member* m = member(*s, c.arg, srv);
                const auto sym = srv.isupport.symbol_for_mode(c.mode);
                if (m == nullptr || !sym) break;
                std::erase(m->prefixes, *sym);
                if (c.adding) {
                    // keep the symbols ordered by rank
                    m->prefixes += *sym;
                    std::ranges::sort(m->prefixes, {}, [&](char x) { return srv.isupport.rank_of_symbol(x).value_or(99); });
                }
                members_changed = true;
                break;
            }
            case irc::ModeKind::flag:
            case irc::ModeKind::set_arg:
            case irc::ModeKind::always_arg: {
                std::string flags = s->modes.empty() ? std::string{"+"} : s->modes.substr(0, s->modes.find(' '));
                std::erase(flags, c.mode);
                if (c.adding) flags += c.mode;
                s->modes = flags;
                break;
            }
            case irc::ModeKind::list: break;
        }
    }
    if (members_changed) sort_members(srv, *s);
    print(*s, Ev::chan_mode, {in.m.source.nick, desc, s->name}, in.at);
}

void Client::on_away(In& in) {
    for (Session& s : sessions_) {
        if (s.server != in.srv.id) continue;
        if (Member* m = member(s, in.m.source.nick, in.srv)) {
            m->away = !in.m.params.empty();
            ++s.members_rev;
            touch(s);
        }
    }
}

void Client::on_account(In& in) {
    const std::string_view acct = in.m.param(0);
    for (Session& s : sessions_)
        if (s.server == in.srv.id)
            if (Member* m = member(s, in.m.source.nick, in.srv)) m->account = acct == "*" ? "" : std::string{acct};
}

void Client::on_chghost(In& in) {
    for (Session& s : sessions_)
        if (s.server == in.srv.id)
            if (Member* m = member(s, in.m.source.nick, in.srv)) {
                m->user = in.m.param(0);
                m->host = in.m.param(1);
                ++s.members_rev;
            }
}

void Client::on_invite(In& in) {
    if (!in.is_me(in.m.param(0))) return;   // invite-notify about someone else
    if (ignoring(in.srv, in.m.source, Ignore::invite)) { ++ignored.invite; ++rev_; return; }
    print(front(in.srv), Ev::invited, {std::string{in.m.param(1)}, in.m.source.nick, in.srv.name}, in.at, Activity::highlight, true);
    if (join_on_invite && in.srv.isupport.is_channel(in.m.param(1))) send(in, "JOIN " + std::string{in.m.param(1)});
}

void Client::on_error(In& in) { print(server_tab(in.srv), Ev::server_error, {std::string{in.m.trailing()}}, in.at); }

// ── IRCv3: batches, history, tags, deletes, read markers ─────────────────────────

Line* Client::find_line(Server& srv, std::string_view target, std::string_view msgid, Session** where) {
    if (msgid.empty()) return nullptr;
    const auto look = [&](Session& s) -> Line* {
        for (auto it = s.lines.rbegin(); it != s.lines.rend(); ++it)
            if (it->msgid == msgid) { if (where) *where = &s; return &*it; }
        return nullptr;
    };
    if (Session* s = find_mut(srv.id, target)) if (Line* l = look(*s)) return l;
    for (Session& s : sessions_)
        if (s.server == srv.id) if (Line* l = look(s)) return l;
    return nullptr;
}

Effects Client::request_history(Server& srv, Session& s, std::string_view how) {
    if (!srv.online() || s.history_loading) return {};
    const bool v1 = srv.has_cap("chathistory"), draft = srv.has_cap("draft/chathistory");
    if (!(v1 || draft) || !srv.has_cap("batch")) return {};
    s.history_loading = true;
    return {fx::Send{srv.id, std::format("CHATHISTORY {} {}", how.substr(0, how.find(' ')), std::string{s.name} + " " + std::string{how.substr(how.find(' ') + 1)})}};
}

/// The lines a CHATHISTORY batch brought, put in their place by time; ones
/// already here (by msgid, or the same nick and text a moment apart) skipped.
void Client::merge_history(Session& s) {
    s.history_loading = false;
    if (s.history_buf.empty()) { s.history_done = true; touch(s); return; }
    std::size_t added = 0, before_marker = 0;
    for (Line& h : s.history_buf) {
        const bool dup = std::ranges::any_of(s.lines, [&](const Line& l) {
            if (!h.msgid.empty() && l.msgid == h.msgid) return true;
            const auto gap = l.at > h.at ? l.at - h.at : h.at - l.at;
            return l.nick == h.nick && gap < std::chrono::seconds{5} && irc::strip_irc(l.text) == irc::strip_irc(h.text);
        });
        if (dup) continue;
        const auto at = std::ranges::upper_bound(s.lines, h.at, {}, &Line::at);
        const std::size_t idx = static_cast<std::size_t>(at - s.lines.begin());
        if (s.marker && s.first_line + idx < *s.marker) ++before_marker;
        s.lines.insert(at, std::move(h));
        ++added;
    }
    s.history_buf.clear();
    if (s.marker) *s.marker += before_marker;
    if (added == 0) s.history_done = true;
    ++s.edit_rev;
    touch(s);
}

void Client::on_batch(In& in) {
    const std::string_view ref = in.m.param(0);
    if (ref.starts_with('+')) {
        in.srv.batches.emplace_back(std::string{ref.substr(1)}, std::format("{} {}", in.m.param(1), in.m.param(2)));
        return;
    }
    const auto it = std::ranges::find(in.srv.batches, ref.substr(1), &std::pair<std::string, std::string>::first);
    if (it == in.srv.batches.end()) return;
    const std::string what = it->second;
    in.srv.batches.erase(it);
    if (what.starts_with("chathistory ") || what.starts_with("draft/chathistory "))
        if (Session* s = find_mut(in.srv.id, std::string_view{what}.substr(what.find(' ') + 1))) merge_history(*s);
}

/// CHATHISTORY TARGETS: the conversations with something new; open the
/// private ones and fetch them (channels fetch their own when joined).
void Client::on_chathistory(In& in) {
    if (in.m.param(0) != "TARGETS") return;
    const std::string_view target = in.m.param(1);
    if (target.empty() || in.srv.isupport.is_channel(target)) return;
    Session& q = open(in.srv, Kind::query, target);
    for (auto e : request_history(in.srv, q, "LATEST * 100")) in.out.push_back(std::move(e));
}

/// TAGMSG: someone typing, or a reaction.
void Client::on_tagmsg(In& in) {
    Server& srv = in.srv;
    std::string_view target = in.m.param(0);
    const std::string& nick = in.m.source.nick;
    const bool to_channel = srv.isupport.is_channel(target);
    const std::string_view where = to_channel ? target : in.from_me() ? target : std::string_view{nick};
    if (const auto t = in.m.tag("+typing").has_value() ? in.m.tag("+typing") : in.m.tag("+draft/typing"); t && !in.from_me() && !history_) {
        Session* s = find_mut(srv.id, where);
        if (s == nullptr) return;
        std::erase_if(s->typing, [&](const auto& x) { return srv.isupport.casemap.equal(x.first, nick); });
        if (*t == "active") s->typing.emplace_back(nick, in.at + std::chrono::seconds{6});
        else if (*t == "paused") s->typing.emplace_back(nick, in.at + std::chrono::seconds{30});
        touch(*s);
        return;
    }
    const auto react = in.m.tag("+draft/react").has_value() ? in.m.tag("+draft/react") : in.m.tag("+react");
    const auto unreact = in.m.tag("+draft/unreact");
    const auto to = in.m.tag("+draft/reply").has_value() ? in.m.tag("+draft/reply") : in.m.tag("+reply");
    if ((!react && !unreact) || !to) return;
    Session* s = nullptr;
    Line* l = find_line(srv, where, *to, &s);
    if (l == nullptr) return;
    const std::string emoji{react ? *react : *unreact};
    auto r = std::ranges::find(l->reactions, emoji, &Reaction::emoji);
    if (react) {
        if (r == l->reactions.end()) { l->reactions.push_back({emoji, {}}); r = l->reactions.end() - 1; }
        if (!std::ranges::contains(r->nicks, nick)) r->nicks.push_back(nick);
    } else if (r != l->reactions.end()) {
        std::erase(r->nicks, nick);
        if (r->nicks.empty()) l->reactions.erase(r);
    }
    ++s->edit_rev;
    touch(*s);
}

/// REDACT target msgid [reason]: a message deleted.
void Client::on_redact(In& in) {
    Session* s = nullptr;
    Line* l = find_line(in.srv, in.m.param(0), in.m.param(1), &s);
    if (l == nullptr || l->redacted) return;
    l->redacted = true;
    const auto tab = l->text.find('\t');
    const bool by_other = !in.m.source.nick.empty() && in.m.source.nick != l->nick;
    std::string why = by_other ? std::format("deleted by {}", in.m.source.nick) : "message deleted";
    if (in.m.params.size() > 2 && !in.m.trailing().empty()) why += ": " + std::string{in.m.trailing()};
    l->text = (tab == std::string::npos ? std::string{} : l->text.substr(0, tab + 1)) + "\x1d\x03" "14(" + why + ")\x0f";
    l->reactions.clear();
    ++s->edit_rev;
    touch(*s);
}

/// MARKREAD target timestamp=...: read on another client up to there.
void Client::on_markread(In& in) {
    Session* s = find_mut(in.srv.id, in.m.param(0));
    if (s == nullptr) return;
    const std::string_view ts = in.m.param(1);
    if (!ts.starts_with("timestamp=")) return;
    const auto t = parse_server_time(ts.substr(10));
    if (!t) return;
    s->read_at = *t;
    if (s->id != focused_ && !s->lines.empty() && *t >= s->lines.back().at) {
        s->unread = 0;
        s->mentions = 0;
        s->activity = Activity::none;
        s->marker = s->line_count();
    }
    touch(*s);
}

/// SETNAME: someone's real name changed.
void Client::on_setname(In& in) {
    for (Session& s : sessions_)
        if (s.server == in.srv.id)
            if (Member* m = member(s, in.m.source.nick, in.srv)) { m->realname = in.m.trailing(); ++s.members_rev; }
    if (in.from_me()) print_server(in.srv, std::format("Your real name is now {}", in.m.trailing()), in.at);
}

/// RENAME old new [reason]: a channel got a new name; its tab follows.
void Client::on_rename(In& in) {
    Session* s = find_mut(in.srv.id, in.m.param(0));
    if (s == nullptr) return;
    s->name = in.m.param(1);
    print(*s, Ev::generic, {"\x03" "26--\x0f", std::format("{} is now called {}{}", in.m.param(0), in.m.param(1),
                                                         in.m.params.size() > 2 ? ": " + std::string{in.m.trailing()} : "")}, in.at);
}

/// FAIL / WARN / NOTE command code [context...] :description.
void Client::on_standard_reply(In& in) {
    const std::string_view kind = in.m.command;
    const std::string_view cmd = in.m.param(0);
    const std::string mark = kind == "FAIL" ? "\x03" "04\u2715\x0f" : kind == "WARN" ? "\x03" "07\u26a0\x0f" : "\x03" "12\u2139\x0f";
    if (cmd == "CHATHISTORY") {   // no history here after all: stop waiting
        for (Session& s : sessions_) if (s.server == in.srv.id) s.history_loading = false;
        if (kind != "FAIL") return;
    }
    print(front(in.srv), Ev::generic, {mark, std::format("{}{}", cmd == "*" ? "" : std::string{cmd} + ": ", in.m.trailing())}, in.at,
          kind == "FAIL" ? Activity::message : Activity::data);
}

// ── IRCv3: what the user does ──────────────────────────────────────────────────────

bool Client::can_reply(SessionId id) const {
    const Session* s = session(id);
    const Server* srv = s ? server(s->server) : nullptr;
    return srv != nullptr && srv->online() && s->kind != Kind::server && srv->has_cap("message-tags");
}
bool Client::can_redact(SessionId id) const {
    const Session* s = session(id);
    const Server* srv = s ? server(s->server) : nullptr;
    return srv != nullptr && srv->online() && srv->has_cap("draft/message-redaction");
}
bool Client::has_history(SessionId id) const {
    const Session* s = session(id);
    const Server* srv = s ? server(s->server) : nullptr;
    return srv != nullptr && (srv->has_cap("chathistory") || srv->has_cap("draft/chathistory")) && srv->has_cap("batch");
}
const Line* Client::by_msgid(SessionId id, std::string_view msgid) const {
    const Session* s = session(id);
    if (s == nullptr || msgid.empty()) return nullptr;
    for (auto it = s->lines.rbegin(); it != s->lines.rend(); ++it) if (it->msgid == msgid) return &*it;
    return nullptr;
}

Effects Client::typing(SessionId id, std::string_view state) {
    if (!send_typing || !can_reply(id)) return {};
    const Session* s = session(id);
    return {fx::Send{s->server, std::format("@+typing={} TAGMSG {}", state, s->name)}};
}

Effects Client::react(SessionId id, std::size_t abs, std::string_view emoji) {
    Session* s = session_mut(id);
    if (s == nullptr || abs < s->first_line || abs >= s->line_count() || !can_reply(id)) return {};
    Line& l = s->lines[abs - s->first_line];
    if (l.msgid.empty() || l.redacted) return {};
    Server* srv = server(s->server);
    const auto r = std::ranges::find(l.reactions, emoji, &Reaction::emoji);
    const bool mine = r != l.reactions.end() && std::ranges::contains(r->nicks, srv->nick);
    Effects out{fx::Send{srv->id, std::format("@+draft/{}={};+draft/reply={} TAGMSG {}", mine ? "unreact" : "react", escape_tag(emoji),
                                              escape_tag(l.msgid), s->name)}};
    if (!srv->has_cap("echo-message")) {   // no echo: show it now
        if (mine) {
            std::erase(r->nicks, srv->nick);
            if (r->nicks.empty()) l.reactions.erase(r);
        } else if (r != l.reactions.end()) r->nicks.push_back(srv->nick);
        else l.reactions.push_back({std::string{emoji}, {srv->nick}});
        ++s->edit_rev;
        touch(*s);
    }
    return out;
}

Effects Client::redact(SessionId id, std::size_t abs) {
    Session* s = session_mut(id);
    if (s == nullptr || abs < s->first_line || abs >= s->line_count() || !can_redact(id)) return {};
    const Line& l = s->lines[abs - s->first_line];
    if (l.msgid.empty() || l.redacted) return {};
    return {fx::Send{s->server, std::format("REDACT {} {}", s->name, l.msgid)}};
}

Effects Client::load_older(SessionId id) {
    Session* s = session_mut(id);
    if (s == nullptr || s->history_done || s->kind == Kind::server) return {};
    Server* srv = server(s->server);
    if (srv == nullptr) return {};
    // before the oldest line we have: by its id when it has one
    const Line* oldest = nullptr;
    for (const Line& l : s->lines) if (l.ev != Ev::disconnected && l.ev != Ev::connected) { oldest = &l; break; }
    const std::string from = oldest == nullptr ? std::string{"*"}
                           : !oldest->msgid.empty() ? "msgid=" + oldest->msgid : "timestamp=" + format_server_time(oldest->at);
    return request_history(*srv, *s, std::format("BEFORE {} 100", from));
}

// ── numerics ────────────────────────────────────────────────────────────

void Client::on_numeric(In& in, int n) {
    using irc::Reply;
    Server& srv = in.srv;
    const irc::Message& m = in.m;
    const auto rest = [&](std::size_t from) { return join_params(m, from); };

    // the channel's lists: 367/368 bans, 348/349 exceptions, 346/347 invites, 728/729 quiets
    const auto list_mode = [&]() -> char {
        switch (n) {
            case 367: case 368: return 'b';
            case 348: case 349: return 'e';
            case 346: case 347: return 'I';
            case 728: case 729: return 'q';
            default: return 0;
        }
    };
    if (const char mode = list_mode()) {
        const bool end = n == 368 || n == 349 || n == 347 || n == 729;
        Session* s = find_mut(srv.id, m.param(1));
        const bool quiet = s != nullptr && s->masks_quiet > 0;
        if (s != nullptr && !end) {
            if (s->masks_open.find(mode) == std::string::npos) {
                std::erase_if(s->masks, [&](const MaskEntry& e) { return e.mode == mode; });
                s->masks_open += mode;
            }
            // 728 carries the mode letter before the mask
            const std::size_t at = n == 728 ? 3 : 2;
            s->masks.push_back({mode, std::string{m.param(at)}, irc::Source::parse(m.param(at + 1)).nick, from_unix(m.param(at + 2))});
            ++s->masks_rev;
            ++rev_;
        }
        if (s != nullptr && end) {
            std::erase(s->masks_open, mode);
            if (s->masks_quiet > 0) --s->masks_quiet;
            ++s->masks_rev;
            ++rev_;
        }
        if (!quiet) {
            if (!end && mode == 'b')
                print(front(srv), Ev::ban_list, {std::string{m.param(1)}, std::string{m.param(2)}, irc::Source::parse(m.param(3)).nick,
                                                 when(from_unix(m.param(4)))}, in.at);
            else
                print(front(srv), Ev::server_text, {rest(1)}, in.at);
        }
        return;
    }
    switch (n) {
        case 321:   // LIST starts
            srv.listing.clear();
            srv.listing_open = true;
            ++srv.listing_rev;
            if (!srv.listing_quiet) print_server(srv, rest(1), in.at);
            return;
        case 322: {   // one channel
            if (!srv.listing_open) { srv.listing.clear(); srv.listing_open = true; }
            int users = 0;
            const std::string_view u = m.param(2);
            std::from_chars(u.data(), u.data() + u.size(), users);
            std::string topic{m.params.size() > 3 ? m.trailing() : std::string_view{}};
            // "[+nt] topic": the modes some servers put in front
            if (topic.starts_with("[+") && topic.find("] ") != std::string::npos) topic.erase(0, topic.find("] ") + 2);
            srv.listing.push_back({std::string{m.param(1)}, users, std::move(topic)});
            ++srv.listing_rev;
            if (srv.listing.size() % 64 == 0) ++rev_;
            if (!srv.listing_quiet) print_server(srv, std::format("{} {} {}", m.param(1), m.param(2), srv.listing.back().topic), in.at);
            return;
        }
        case 323:   // LIST ends
            srv.listing_open = false;
            ++srv.listing_rev;
            ++rev_;
            if (!srv.listing_quiet) print_server(srv, m.trailing(), in.at);
            srv.listing_quiet = false;
            return;
        case 730: case 731:   // MONITOR: online / offline, comma separated
            for (auto t : std::views::split(m.trailing(), ',')) {
                const std::string_view who{t.begin(), t.end()};
                if (who.empty()) continue;
                const std::string nick = irc::Source::parse(who).nick;
                friend_state(srv, nick, n == 730, in.at);
                // the nick you wanted went offline: take it
                if (n == 731 && !srv.want_nick.empty() && srv.isupport.casemap.equal(nick, srv.want_nick)) send(in, "NICK " + srv.want_nick);
            }
            return;
        case 422:   // no MOTD: registration is done all the same
            after_motd(srv, in.out, in.at);
            break;
        case 732: case 733: return;   // the MONITOR list, and its end
        case 734:                     // the list is full
            print_server(srv, rest(1), in.at);
            return;
        case 303: {   // ISON: the friends online now
            std::vector<std::string_view> on;
            for (auto t : std::views::split(m.trailing(), ' '))
                if (t.begin() != t.end()) on.emplace_back(t.begin(), t.end());
            for (const std::string& f : friends)
                friend_state(srv, f, std::ranges::any_of(on, [&](std::string_view x) { return srv.isupport.casemap.equal(x, f); }), in.at);
            if (!srv.want_nick.empty() && std::ranges::none_of(on, [&](std::string_view x) { return srv.isupport.casemap.equal(x, srv.want_nick); }))
                send(in, "NICK " + srv.want_nick);
            return;
        }
        default: break;
    }
    switch (static_cast<Reply>(n)) {
        case Reply::welcome: registered(in); return;
        case Reply::isupport:
            srv.isupport.apply(m);
            print_server(srv, rest(1), in.at);
            return;
        case Reply::motd: case Reply::motdstart: case Reply::endofmotd:
            print(server_tab(srv), Ev::motd, {std::string{m.trailing()}}, in.at);
            if (n == +Reply::endofmotd) after_motd(srv, in.out, in.at);
            return;
        case Reply::topic:
            grab(m.trailing());
            if (Session* s = find_mut(srv.id, m.param(1))) {
                s->topic = m.trailing();
                print(*s, Ev::topic, {s->name, s->topic}, in.at, Activity::none);
            }
            return;
        case Reply::notopic:
            if (Session* s = find_mut(srv.id, m.param(1))) s->topic.clear();
            return;
        case Reply::topicwhotime:
            if (Session* s = find_mut(srv.id, m.param(1))) {
                s->topic_by = irc::Source::parse(m.param(2)).nick;
                s->topic_at = from_unix(m.param(3));
                print(*s, Ev::topic_creation, {s->name, s->topic_by, when(s->topic_at)}, in.at, Activity::none);
            }
            return;
        case Reply::namreply: {
            Session* s = find_mut(srv.id, m.param(2));
            if (s == nullptr || (!s->names_open && !s->members.empty() && !s->joined)) {
                print(front(srv), Ev::server_text, {std::format("{}: {}", m.param(2), m.trailing())}, in.at);
                return;
            }
            if (!s->names_open) { s->members.clear(); s->names_open = true; }
            for (auto e : std::views::split(m.trailing(), ' ')) {
                const std::string_view entry{e.begin(), e.end()};
                if (entry.empty()) continue;
                const auto [syms, who] = srv.isupport.split_prefixes(entry);
                const irc::Source src = irc::Source::parse(who);
                s->members.push_back(Member{.nick = src.nick, .prefixes = std::string{syms}, .user = src.user, .host = src.host});
            }
            return;
        }
        case Reply::endofnames:
            if (Session* s = find_mut(srv.id, m.param(1))) {
                s->names_open = false;
                sort_members(srv, *s);
                touch(*s);
                if (s->joined && s->members.size() <= 500) {
                    srv.who_pending.emplace_back(s->name);
                    send(in, "WHO " + s->name);
                }
            }
            return;
        case Reply::whoreply: {
            // me chan user host server nick flags :hops realname
            const std::string_view chan = m.param(1);
            const bool silent = std::ranges::any_of(srv.who_pending, [&](const std::string& c) { return srv.isupport.casemap.equal(c, chan); });
            if (Session* s = find_mut(srv.id, chan))
                if (Member* mb = member(*s, m.param(5), srv)) {
                    mb->user = m.param(2);
                    mb->host = m.param(3);
                    mb->away = m.param(6).starts_with('G');
                    const auto [hops, real] = word(m.trailing());
                    mb->realname = real;
                    ++s->members_rev;
                }
            if (!silent) print(front(srv), Ev::server_text, {rest(1)}, in.at);
            return;
        }
        case Reply::endofwho: {
            const auto before = srv.who_pending.size();
            std::erase_if(srv.who_pending, [&](const std::string& c) { return srv.isupport.casemap.equal(c, m.param(1)); });
            if (before == srv.who_pending.size()) print(front(srv), Ev::server_text, {std::string{m.trailing()}}, in.at);
            ++rev_;
            return;
        }
        case Reply::channelmodeis:
            if (Session* s = find_mut(srv.id, m.param(1))) {
                s->modes = rest(2);
                touch(*s);
            }
            return;
        case Reply::creationtime:
            if (Session* s = find_mut(srv.id, m.param(1)))
                print(*s, Ev::chan_creation, {s->name, when(from_unix(m.param(2)))}, in.at, Activity::none);
            return;
        case Reply::away:
            print(front(srv), Ev::user_away, {std::string{m.param(1)}, std::string{m.trailing()}}, in.at);
            return;
        case Reply::unaway: case Reply::nowaway:
            srv.away = n == +Reply::nowaway;
            if (!srv.away) { srv.away_replied.clear(); srv.auto_away = false; }
            print_server(srv, m.trailing(), in.at);
            ++rev_;
            return;
        case Reply::whoisuser:
            print(front(srv), Ev::whois, {std::string{m.param(1)}, std::format("({}@{}): {}", m.param(2), m.param(3), m.trailing())}, in.at);
            return;
        case Reply::whoisserver: case Reply::whoisoperator: case Reply::whoisidle: case Reply::whoischannels:
        case Reply::whoisaccount: case Reply::whoishost: case Reply::endofwhois:
            print(front(srv), Ev::whois, {std::string{m.param(1)}, rest(2)}, in.at);
            return;
        case Reply::nicknameinuse: case Reply::erroneusnickname:
            if (srv.state == LinkState::registering) {
                const std::string next = srv.nick_tries++ == 0 && !srv.cfg.nick2.empty() ? srv.cfg.nick2 : srv.nick + "_";
                print(server_tab(srv), Ev::nick_in_use, {srv.nick, next}, in.at);
                srv.nick = next;
                send(in, "NICK " + next);
            } else {
                print(front(srv), Ev::server_error, {std::format("{}: {}", m.param(1), m.trailing())}, in.at);
            }
            return;
        case Reply::bannedfromchan:
            print(front(srv), Ev::banned, {std::string{m.param(1)}}, in.at);
            return;
        case Reply::loggedin: case Reply::loggedout:
            print_server(srv, m.trailing(), in.at);
            return;
        case Reply::saslsuccess:
            print_server(srv, m.trailing(), in.at);
            if (srv.state == LinkState::registering) send(in, "CAP END");
            return;
        case Reply::saslfail: case Reply::sasltoolong: case Reply::saslaborted: case Reply::saslalready:
            print(server_tab(srv), Ev::server_error, {std::string{m.trailing()}}, in.at);
            if (srv.state == LinkState::registering) send(in, "CAP END");
            return;
        default: break;
    }
    if (irc::is_error(n)) {
        // "<nick> <thing> :reason" -> "thing: reason"
        const std::string what = m.params.size() > 2 ? join_params(irc::Message{"", {m.params.begin() + 1, m.params.end() - 1}}, 0) : "";
        print(front(srv), Ev::server_error, {what.empty() ? std::string{m.trailing()} : std::format("{}: {}", what, m.trailing())}, in.at);
        return;
    }
    print_server(srv, rest(1), in.at);
}

// ── the input box ───────────────────────────────────────────────────────

Effects Client::input(SessionId sid, std::string_view text, Time now) {
    Session* here = session_mut(sid);
    if (here == nullptr) return {};
    Server* srvp = server(here->server);
    if (srvp == nullptr) return {};
    Server& srv = *srvp;
    Effects out;
    // you're here: back from an automatic away
    if (!internal_) for (auto e : user_active(now)) out.push_back(std::move(e));
    const auto send = [&](std::string line) { out.push_back(fx::Send{srv.id, std::move(line)}); };
    const auto note = [&](std::string_view msg) { print(*session_mut(sid), Ev::server_text, {std::string{msg}}, now, Activity::none); };
    const auto offline = [&] {
        if (srv.online() || srv.state == LinkState::registering) return false;
        note("not connected: use /server or the Network List");
        return true;
    };
    // a message to a channel or a nick; shown locally unless the server echoes
    // it back (echo-message: then it comes with its id, as everyone sees it)
    const bool echo = srv.has_cap("echo-message");
    const auto say = [&](std::string_view target, std::string_view msg_in) {
        if (offline()) return;
        const std::string expanded = shortcodes ? expand_shortcodes(msg_in) : std::string{msg_in};
        const std::string_view msg = expanded;
        Session* dest = find_mut(srv.id, target);
        // the first chunk answers what the reply bar pointed at
        std::string reply = srv.has_cap("message-tags") ? std::exchange(reply_to_next, {}) : std::string{};
        reply_to_next.clear();
        for (const std::string& part : split_message(msg, 400)) {
            send(std::format("{}PRIVMSG {} :{}", reply.empty() ? "" : "@+draft/reply=" + escape_tag(reply) + " ", target, part));
            if (echo) { reply.clear(); continue; }
            if (dest != nullptr) {
                const Member* mb = dest->kind == Kind::channel ? member(*dest, srv.nick, srv) : nullptr;
                const std::size_t had = dest->lines.size();
                print(*dest, Ev::your_message, {srv.nick, part, mb && mb->top() ? std::string(1, mb->top()) : ""}, now, Activity::none);
                if (dest->lines.size() > had || (!dest->lines.empty() && dest->lines.size() == scrollback)) {
                    dest->lines.back().nick = srv.nick;
                    dest->lines.back().reply_to = reply;
                }
            } else {
                print(*session_mut(sid), Ev::message_send, {std::string{target}, part}, now, Activity::none);
            }
            reply.clear();
        }
    };

    if (!text.starts_with('/') || text.starts_with("//")) {
        if (text.starts_with("//")) text.remove_prefix(1);
        if (text.empty()) return out;
        if (here->kind == Kind::server) { note("not in a channel: /join #channel, or /msg nick text"); return out; }
        say(here->name, text);
        return out;
    }

    const auto [cmd_raw, args] = word(text.substr(1));
    const std::string cmd = lower_ascii(cmd_raw);
    const auto [a1, rest1] = word(args);
    const std::string here_name = here->name;
    const bool in_channel = here->kind == Kind::channel;

    switch (fnv1a(cmd)) {
        case "join"_cmd: case "j"_cmd:
            if (a1.empty()) { note("usage: /join #channel [key]"); break; }
            if (!offline()) {
                std::string chan{a1};
                if (!srv.isupport.is_channel(chan)) chan.insert(chan.begin(), '#');
                send(rest1.empty() ? "JOIN " + chan : std::format("JOIN {} {}", chan, rest1));
            }
            break;
        case "part"_cmd: case "leave"_cmd: {
            const bool named = srv.isupport.is_channel(a1);
            const std::string chan = named ? std::string{a1} : here_name;
            const std::string_view reason = named ? rest1 : args;
            if (!named && !in_channel) { note("usage: /part [#channel] [reason]"); break; }
            if (!offline()) send(reason.empty() ? "PART " + chan : std::format("PART {} :{}", chan, reason));
            break;
        }
        case "msg"_cmd: case "m"_cmd:
            if (a1.empty() || rest1.empty()) { note("usage: /msg nick text"); break; }
            say(a1, rest1);
            break;
        case "say"_cmd:
            if (here->kind == Kind::server) { note("not in a channel"); break; }
            say(here_name, args);
            break;
        case "query"_cmd: {
            if (a1.empty()) { note("usage: /query nick [text]"); break; }
            const SessionId q = open(srv, Kind::query, a1).id;
            out.push_back(fx::Focus{q});
            if (!rest1.empty()) say(a1, rest1);
            break;
        }
        case "me"_cmd: case "action"_cmd: {
            if (here->kind == Kind::server || args.empty()) { note("usage: /me action (in a channel or a query)"); break; }
            if (offline()) break;
            const std::string act = shortcodes ? expand_shortcodes(args) : std::string{args};
            send(std::format("PRIVMSG {} :{}", here_name, irc::make_ctcp("ACTION", act)));
            if (echo) break;
            Session* h = session_mut(sid);
            const Member* mb = h->kind == Kind::channel ? member(*h, srv.nick, srv) : nullptr;
            print(*h, Ev::your_action, {srv.nick, act, mb && mb->top() ? std::string(1, mb->top()) : ""}, now, Activity::none);
            break;
        }
        // the little ones every client grows a script for
        case "shrug"_cmd: case "tableflip"_cmd: case "unflip"_cmd: case "lenny"_cmd: {
            if (here->kind == Kind::server) { note("not in a channel"); break; }
            const std::string_view face = cmd == "shrug" ? "¯\\_(ツ)_/¯" : cmd == "tableflip" ? "(╯°□°)╯︵ ┻━┻"
                                        : cmd == "unflip" ? "┬─┬ノ( º _ ºノ)" : "( ͡° ͜ʖ ͡°)";
            say(here_name, args.empty() ? std::string{face} : std::format("{} {}", args, face));
            break;
        }
        case "slap"_cmd:
            if (here->kind == Kind::server || a1.empty()) { note("usage: /slap nick (in a channel or a query)"); break; }
            for (auto e : input(sid, std::format("/me slaps {} around a bit with a large trout", a1), now)) out.push_back(std::move(e));
            break;
        case "seen"_cmd: {
            if (a1.empty()) { note("usage: /seen nick"); break; }
            std::vector<std::string> where;
            for (const Session& s : sessions_)
                if (s.server == srv.id && s.kind == Kind::channel &&
                    std::ranges::any_of(s.members, [&](const Member& mb) { return srv.isupport.casemap.equal(mb.nick, a1); }))
                    where.push_back(s.name);
            const Seen* seen = last_seen(srv.id, a1);
            const auto ago = [&](Time t) {
                const auto m = std::chrono::duration_cast<std::chrono::minutes>(now - t).count();
                return m < 1 ? std::string{"just now"} : m < 60 ? std::format("{} min ago", m)
                     : m < 48 * 60 ? std::format("{} h {} min ago", m / 60, m % 60) : std::format("{} days ago", m / 1440);
            };
            std::string said;
            if (!where.empty()) {
                said = std::format("{} is here now, in", a1);
                for (const std::string& w : where) said += " " + w;
                if (seen) said += std::format("; last {}, {}", seen->what, ago(seen->at));
            } else if (seen) said = std::format("{} was last seen {}, {}", a1, seen->what, ago(seen->at));
            else said = std::format("I haven't seen {} since ircpp started", a1);
            note(said);
            break;
        }
        case "nctcp"_cmd:
            // a CTCP answer (what CTCP Replies run): /nctcp nick REQUEST text
            if (a1.empty() || rest1.empty()) { note("usage: /nctcp nick REQUEST [text]"); break; }
            if (!offline()) {
                const auto [req, req_args] = word(rest1);
                send(std::format("NOTICE {} :{}", a1, irc::make_ctcp(req, req_args)));
            }
            break;
        case "notice"_cmd:
            if (a1.empty() || rest1.empty()) { note("usage: /notice target text"); break; }
            if (offline()) break;
            send(std::format("NOTICE {} :{}", a1, rest1));
            print(*session_mut(sid), Ev::notice_send, {std::string{a1}, std::string{rest1}}, now, Activity::none);
            break;
        case "nick"_cmd:
            if (a1.empty()) { note("usage: /nick newnick"); break; }
            srv.want_nick.clear();   // your choice now: don't take the old one back
            if (srv.state == LinkState::offline) { srv.nick = a1; srv.cfg.nick = a1; note(std::format("you will be {}", a1)); break; }
            send("NICK " + std::string{a1});
            break;
        case "topic"_cmd: {
            const bool named = srv.isupport.is_channel(a1);
            const std::string chan = named ? std::string{a1} : here_name;
            const std::string_view t = named ? rest1 : args;
            if (!named && !in_channel) { note("usage: /topic [#channel] [new topic]"); break; }
            if (offline()) break;
            send(t.empty() ? "TOPIC " + chan : std::format("TOPIC {} :{}", chan, t));
            break;
        }
        case "mode"_cmd:
            if (offline()) break;
            send(srv.isupport.is_channel(a1) || a1 == srv.nick ? "MODE " + std::string{args}
                                                                : std::format("MODE {} {}", in_channel ? here_name : srv.nick, args));
            break;
        case "op"_cmd: case "deop"_cmd: case "voice"_cmd: case "devoice"_cmd: case "hop"_cmd: case "dehop"_cmd: {
            if (!in_channel || args.empty()) { note(std::format("usage: /{} nick [nick ...] (in a channel)", cmd)); break; }
            if (offline()) break;
            const bool add = !cmd.starts_with("de");
            const char mode = cmd.ends_with("op") ? (cmd.ends_with("hop") ? 'h' : 'o') : 'v';
            std::vector<std::string> nicks;
            for (auto w : std::views::split(args, ' ')) if (!std::ranges::empty(w)) nicks.emplace_back(std::string_view{w.begin(), w.end()});
            for (std::size_t i = 0; i < nicks.size(); i += static_cast<std::size_t>(std::max(srv.isupport.modes, 1))) {
                const std::size_t n = std::min(nicks.size() - i, static_cast<std::size_t>(std::max(srv.isupport.modes, 1)));
                std::string line = std::format("MODE {} {}{}", here_name, add ? '+' : '-', std::string(n, mode));
                for (std::size_t k = i; k < i + n; ++k) (line += ' ') += nicks[k];
                send(std::move(line));
            }
            break;
        }
        case "kick"_cmd:
            if (!in_channel || a1.empty()) { note("usage: /kick nick [reason] (in a channel)"); break; }
            if (!offline()) send(std::format("KICK {} {} :{}", here_name, a1, rest1.empty() ? srv.nick : rest1));
            break;
        case "ban"_cmd:
            if (!in_channel || a1.empty()) { note("usage: /ban nick|mask (in a channel)"); break; }
            if (!offline()) {
                std::string mask{a1};
                if (mask.find_first_of("!@*") == std::string::npos) {
                    const Member* mb = member(*session_mut(sid), a1, srv);
                    mask = mb && !mb->host.empty() ? "*!*@" + mb->host : mask + "!*@*";
                }
                send(std::format("MODE {} +b {}", here_name, mask));
            }
            break;
        case "invite"_cmd:
            if (a1.empty()) { note("usage: /invite nick [#channel]"); break; }
            if (!offline()) send(std::format("INVITE {} {}", a1, rest1.empty() ? std::string_view{here_name} : rest1));
            break;
        case "whois"_cmd: case "wi"_cmd:
            if (a1.empty()) { note("usage: /whois nick"); break; }
            if (!offline()) send("WHOIS " + std::string{args});
            break;
        case "away"_cmd:
            srv.auto_away = false;   // away on purpose: activity doesn't undo it
            srv.away_reason = args.empty() ? std::string{} : std::string{args};
            if (!offline()) send(args.empty() ? std::string{"AWAY :away"} : "AWAY :" + std::string{args});
            break;
        case "back"_cmd:
            if (!offline()) send("AWAY");
            break;
        case "names"_cmd:
            if (!offline()) send("NAMES " + (a1.empty() ? here_name : std::string{a1}));
            break;
        case "list"_cmd:
            if (!offline()) send("LIST " + std::string{args});
            break;
        case "ctcp"_cmd:
            if (a1.empty() || rest1.empty()) { note("usage: /ctcp nick REQUEST [args]"); break; }
            if (!offline()) {
                const auto [req, req_args] = word(rest1);
                std::string upper{req};
                for (char& c : upper) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
                send(std::format("PRIVMSG {} :{}", a1, irc::make_ctcp(upper, req_args)));
                print(*session_mut(sid), Ev::ctcp_send, {std::string{a1}, upper}, now, Activity::none);
            }
            break;
        case "setname"_cmd:
            if (args.empty()) { note("usage: /setname your new real name"); break; }
            if (!srv.has_cap("setname")) { note("this server can't change your real name while connected (no setname)"); break; }
            if (!offline()) send("SETNAME :" + std::string{args});
            break;
        case "quote"_cmd: case "raw"_cmd:
            if (args.empty()) { note("usage: /quote RAW LINE"); break; }
            if (!offline()) send(std::string{args});
            break;
        case "quit"_cmd: case "disconnect"_cmd:
            return disconnect(srv.id, args, now);
        case "reconnect"_cmd:
            return connect(srv.id, now);
        case "server"_cmd: case "connect"_cmd: {
            if (!a1.empty()) {
                // /server host [port] [-tls|-notls]
                srv.cfg.host = a1;
                for (auto w : std::views::split(rest1, ' ')) {
                    const std::string_view s{w.begin(), w.end()};
                    if (s == "-tls" || s == "-ssl") srv.cfg.tls = true;
                    else if (s == "-notls") srv.cfg.tls = false;
                    else if (!s.empty() && (s.front() == '+' || (s.front() >= '0' && s.front() <= '9'))) {
                        if (s.starts_with('+')) srv.cfg.tls = true;
                        const std::string_view digits = s.starts_with('+') ? s.substr(1) : s;
                        std::uint16_t port = 0;
                        if (std::from_chars(digits.data(), digits.data() + digits.size(), port).ec == std::errc{} && port != 0) srv.cfg.port = port;
                    }
                }
                if (srv.cfg.name.empty()) srv.cfg.name = a1;
            }
            if (srv.cfg.host.empty()) { note("usage: /server host [port] [-tls|-notls]"); break; }
            return connect(srv.id, now);
        }
        case "close"_cmd:
            return close(sid, now);
        case "clear"_cmd:
            clear(sid);
            break;
        case "echo"_cmd:
            print(*session_mut(sid), Ev::generic, {"", std::string{args}}, now, Activity::none);
            break;
        case "ignore"_cmd: {
            // /ignore [mask [CHAN PRIV NOTI CTCP DCC INVI ALL UNIGNORE]]
            if (a1.empty()) {
                if (ignores.empty()) note("the ignore list is empty");
                for (const Ignore& i : ignores) note(std::format("ignoring {}", full_mask(i.mask)));
                break;
            }
            unsigned what = 0;
            for (auto w : std::views::split(rest1, ' ')) {
                const std::string t = lower_ascii(std::string_view{w.begin(), w.end()});
                what |= t == "chan" ? Ignore::channel : t == "priv" ? Ignore::priv : t == "noti" ? Ignore::notice
                      : t == "ctcp" ? Ignore::ctcp : t == "dcc" ? Ignore::dcc : t == "invi" ? Ignore::invite
                      : t == "all" ? Ignore::all : t == "unignore" ? Ignore::unignore : 0u;
            }
            if ((what & Ignore::all) == 0) what |= Ignore::all;
            const std::string mask = full_mask(a1);
            if (auto it = std::ranges::find(ignores, mask, &Ignore::mask); it != ignores.end()) it->what = what;
            else ignores.push_back({mask, what});
            ++rev_;
            note(std::format("ignoring {}", mask));
            break;
        }
        case "unignore"_cmd: {
            if (a1.empty()) { note("usage: /unignore mask"); break; }
            const std::string mask = full_mask(a1);
            note(std::erase_if(ignores, [&](const Ignore& i) { return full_mask(i.mask) == mask; }) > 0
                     ? std::format("no longer ignoring {}", mask) : std::format("{} isn't ignored", mask));
            ++rev_;
            break;
        }
        case "notify"_cmd: {
            // /notify nick: add a friend, or remove one already there
            if (a1.empty()) {
                if (friends.empty()) note("the friends list is empty");
                for (const std::string& f : friends) {
                    const bool on = std::ranges::any_of(friends_seen, [&](const FriendSeen& x) { return x.nick == f && x.online; });
                    note(std::format("{}: {}", f, on ? "online" : "offline"));
                }
                break;
            }
            const bool had = std::ranges::contains(friends, a1);
            for (auto e : had ? remove_friend(a1) : add_friend(a1)) out.push_back(std::move(e));
            note(std::format("{} {} the friends list", a1, had ? "removed from" : "added to"));
            break;
        }
        case "help"_cmd:
            note("commands: /join /part /msg /query /me /notice /nick /topic /mode /op /deop /voice /devoice "
                 "/kick /ban /invite /whois /away /back /names /list /ctcp /quote /server /reconnect /quit "
                 "/close /clear /echo /ignore /unignore /notify /seen /shrug /tableflip /unflip /lenny /slap /help "
                 "\u2014 anything else goes to the server as is");
            break;
        default:
            // unknown commands go to the server verbatim: /stats, /motd, /oper ...
            if (!offline()) {
                std::string upper{cmd_raw};
                for (char& c : upper) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
                send(args.empty() ? upper : std::format("{} {}", upper, args));
            }
            break;
    }
    return out;
}

}  // namespace ircpp::core
