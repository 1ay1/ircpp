#pragma once
// ircpp/core/model.hpp — what the client knows: servers, sessions, lines
//
// Plain values, no behaviour beyond small queries: Client (client.hpp) is the
// only thing that changes them, and the UI only reads them. Ids are strong
// types, so a SessionId can't be passed where a ServerId is wanted.

#include "text_events.hpp"

#include <ircpp/irc/isupport.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace ircpp::core {

using Clock = std::chrono::system_clock;
using Time  = Clock::time_point;

enum class ServerId  : std::uint32_t {};
enum class SessionId : std::uint32_t {};

/// How much happened in a session you aren't looking at (tree/tab colour)
enum class Activity : std::uint8_t { none, data, message, highlight };

enum class Kind : std::uint8_t { server, channel, query };

/// How much a conversation may ask for your attention (the tab menu's
/// Notifications): as Settings say, every message, only mentions, or never.
enum class Level : std::uint8_t { usual, all, mentions, mute };

/// One emoji on a message, and who put it there.
struct Reaction {
    std::string emoji;
    std::vector<std::string> nicks;
};

struct Line {
    Time        at{};
    Ev          ev = Ev::generic;
    std::string text;            ///< "left\tright", mIRC-coded
    bool        highlight = false;
    // IRCv3: what the message carried
    std::string msgid;           ///< its id (message-tags): what replies and reactions point at
    std::string nick;            ///< who sent it
    std::string arg;             ///< a nick change's new nick, a mode change's modes
    std::string reply_to;        ///< the msgid it answers (+draft/reply)
    std::vector<Reaction> reactions;   ///< +draft/react on it
    bool        redacted = false;   ///< deleted by its author (or an op)
    bool        bot = false;        ///< sent by a bot (the bot tag)
    bool        history = false;    ///< fetched with CHATHISTORY, not live
};

struct Member {
    std::string nick;
    std::string prefixes;        ///< status symbols, highest first ("@+")
    std::string user, host, account, realname;
    bool        away = false;

    [[nodiscard]] char top() const noexcept { return prefixes.empty() ? '\0' : prefixes.front(); }
};

/// One entry of a channel's ban, exception, invite or quiet list.
struct MaskEntry {
    char        mode = 'b';      ///< b, e, I or q
    std::string mask, by;
    Time        at{};
};

/// One row of a LIST reply: the Channel List window's rows.
struct Listing {
    std::string name;
    int         users = 0;
    std::string topic;
};

/// Who to ignore, and which of their messages.
struct Ignore {
    enum : unsigned { channel = 1, priv = 2, notice = 4, ctcp = 8, dcc = 16, invite = 32, unignore = 64 };
    static constexpr unsigned all = channel | priv | notice | ctcp | dcc | invite;
    std::string mask;            ///< nick!user@host; * and ? match anything
    unsigned    what = all;
    friend bool operator==(const Ignore&, const Ignore&) = default;
};

/// How many messages each kind of ignore has swallowed.
struct IgnoreCounts { int channel = 0, priv = 0, notice = 0, ctcp = 0, invite = 0; };

/// A message that mentioned you (the Mentions window).
struct Mention {
    Time        at{};
    std::string network, where, who, text;
};

/// A friend as one server sees them (MONITOR, or ISON where it's missing).
struct FriendSeen {
    std::string         nick;
    ServerId            server{};
    bool                online = false;
    std::optional<Time> seen;   ///< last seen online
};

struct Session {
    SessionId   id{};
    ServerId    server{};
    Kind        kind = Kind::server;
    std::string name;

    // channels
    std::string topic, topic_by;
    Time        topic_at{};
    std::string modes;           ///< "+nt"
    std::vector<Member> members; ///< sorted: rank, then name
    bool        joined = false;
    bool        names_open = false;   ///< a NAMES reply is coming in
    std::vector<MaskEntry> masks;     ///< the lists the Ban List window shows
    std::string masks_open;           ///< modes whose list is coming in
    int         masks_quiet = 0;      ///< lists asked for by a window: not printed
    std::uint64_t masks_rev = 0;

    std::vector<Line> lines;
    std::size_t first_line = 0;  ///< the number of the first kept line (older ones were trimmed)
    std::optional<std::size_t> marker;   ///< lines read up to (absolute line number)

    Activity activity = Activity::none;
    int      unread = 0, mentions = 0;

    std::uint64_t rev = 0;           ///< bumped on every change
    std::uint64_t members_rev = 0;   ///< bumped when the member list changes
    std::uint64_t edit_rev = 0;      ///< bumped when lines already there change (history, reactions, deletes)

    // IRCv3
    std::vector<std::pair<std::string, Time>> typing;   ///< who is typing here, until when
    std::vector<Line> history_buf;   ///< a CHATHISTORY batch coming in
    bool history_loading = false;    ///< asked for history, waiting
    bool history_done = false;       ///< the server has nothing older
    std::optional<Time> read_at;     ///< read up to here on another client (read-marker)

    [[nodiscard]] std::size_t line_count() const noexcept { return first_line + lines.size(); }
    [[nodiscard]] bool is_channel() const noexcept { return kind == Kind::channel; }
};

/// One network's settings, as the Network List edits them.
struct NetworkConfig {
    std::string   name;
    std::string   host;
    std::uint16_t port = 6697;
    bool          tls = true;
    bool          verify_tls = true;
    std::string   nick = "ircpp", nick2, user = "ircpp", realname = "ircpp user";
    std::string   password;                   ///< server password (PASS)
    std::string   sasl_user, sasl_password;   ///< SASL PLAIN, when set
    std::vector<std::string> autojoin;        ///< "#chan" or "#chan key"
    std::vector<std::string> commands;        ///< run once registered ("msg NickServ ...")
    std::string   quit_message = "Leaving";
    bool          autoconnect = false;
    bool          favourite = false;
    bool          use_global_identity = true;   ///< nick/user/real name from the Network List
    std::string   bouncer;                      ///< "host:port" of the bouncer this goes through ("": direct)

    friend bool operator==(const NetworkConfig&, const NetworkConfig&) = default;
};

enum class LinkState : std::uint8_t { offline, connecting, registering, online };

struct Server {
    ServerId      id{};
    SessionId     tab{};          ///< its server session
    NetworkConfig cfg;
    LinkState     state = LinkState::offline;
    std::string   nick;           ///< ours, as the server knows it
    std::string   name;           ///< the server's own name (from 001's source)
    irc::ISupport isupport;
    std::vector<std::string> caps;   ///< acknowledged capabilities
    bool          away = false;
    std::optional<Time> ping_sent;   ///< a lag probe in flight
    std::chrono::milliseconds lag{};
    int           nick_tries = 0;
    int           generation = 0;    ///< bumped on every connect: names the link
    std::vector<std::string> who_pending;   ///< channels whose WHO reply is silent
    std::vector<std::string> offered_caps;  ///< CAP LS, while it spans several lines
    std::vector<Listing> listing;     ///< the last LIST reply
    bool          listing_open = false;   ///< a LIST reply is coming in
    bool          listing_quiet = false;  ///< asked for by the Channel List: not printed
    std::uint64_t listing_rev = 0;
    std::optional<Time> ison_sent;    ///< friends polled by ISON (no MONITOR)
    std::vector<std::pair<std::string, std::string>> batches;   ///< open BATCHes: ref -> "type target"
    std::optional<Time> left_at;      ///< when the last connection ended (what to fetch on the next)
    std::optional<Time> retry_at;     ///< dropped: when to connect again
    int           retries = 0;        ///< drops in a row (the backoff)
    bool          user_quit = false;  ///< you disconnected: don't come back by yourself
    // what people used to write scripts for
    std::string   want_nick;          ///< the nick to take back when it frees up ("": none)
    bool          auto_away = false;  ///< away because you were idle: activity brings you back
    std::string   away_reason;        ///< what you said going away
    std::vector<std::string> away_replied;   ///< nicks told you're away, since you went
    std::vector<std::pair<std::string, Time>> rejoins;   ///< channels to join again (kicked), and when
    bool          watched = false;    ///< friends and the wanted nick are watched (after the MOTD)
    std::optional<Time> registered_at;

    [[nodiscard]] bool has_cap(std::string_view c) const {
        return std::ranges::find(caps, c) != caps.end();
    }
    [[nodiscard]] bool online() const noexcept { return state == LinkState::online; }
};

// ── what the client asks the outside world to do ───────────────────────

namespace fx {
struct Send       { ServerId server; std::string line; };
struct Connect    { ServerId server; std::string host; std::uint16_t port; bool tls; bool verify; int generation; };
struct Disconnect { ServerId server; };
struct Focus      { SessionId session; };
struct Notify     { std::string title, body; };
struct Beep       {};
}  // namespace fx

using Effect  = std::variant<fx::Send, fx::Connect, fx::Disconnect, fx::Focus, fx::Notify, fx::Beep>;
using Effects = std::vector<Effect>;

}  // namespace ircpp::core
