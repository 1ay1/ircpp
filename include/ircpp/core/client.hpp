#pragma once
// ircpp/core/client.hpp — the IRC client, as a state machine
//
// Client owns every server and session and changes them in response to four
// kinds of input, each returning the Effects the outside world must carry
// out (lines to send, sockets to open, a session to bring to the front):
//
//   connect / disconnect        the user, from the Network List or /server
//   on_open / on_line / on_close   the socket
//   input                       the input box: text, or a /command
//   tick                        the clock: lag probes
//
// It never touches a socket, a clock or the UI itself, so every behaviour is
// a plain function call in a test:
//
//   core::Client c;
//   auto id = c.add_network({.name = "Test", .host = "irc.test"});
//   c.connect(id, now);  c.on_open(id, now);
//   c.on_line(id, ":irc.test 001 ircpp :Welcome", now);

#include "model.hpp"

#include <ircpp/irc/message.hpp>

#include <span>
#include <string_view>
#include <vector>

namespace ircpp::core {

class Client {
public:
    Client();

    // ── networks ───────────────────────────────────────────────────────
    ServerId add_network(NetworkConfig cfg);
    [[nodiscard]] Effects connect(ServerId, Time now);
    [[nodiscard]] Effects disconnect(ServerId, std::string_view reason, Time now);

    // ── the socket ─────────────────────────────────────────────────────
    [[nodiscard]] Effects on_open(ServerId, Time now);
    [[nodiscard]] Effects on_line(ServerId, std::string_view raw, Time now);
    [[nodiscard]] Effects on_close(ServerId, std::string_view reason, Time now);

    // ── the user ───────────────────────────────────────────────────────
    [[nodiscard]] Effects input(SessionId, std::string_view text, Time now);
    [[nodiscard]] Effects tick(Time now);
    /// Bring a session to the front: its activity is cleared, the marker
    /// line moves to where you left it.
    void focus(SessionId);
    [[nodiscard]] Effects close(SessionId, Time now);
    void clear(SessionId);
    /// Everything in a session counts as read: the marker line moves to its end.
    void mark_read(SessionId);

    // ── the windows' requests ──────────────────────────────────────────
    /// LIST, for the Channel List window (the reply isn't printed).
    [[nodiscard]] Effects request_listing(ServerId);
    /// MODE #chan +b (or e, I, q), for the Ban List window.
    [[nodiscard]] Effects request_masks(SessionId, char mode);
    /// Start or stop watching a friend on every server.
    [[nodiscard]] Effects add_friend(std::string_view nick);
    [[nodiscard]] Effects remove_friend(std::string_view nick);
    /// Whether a message from `who` of this kind (Ignore::channel ...) is dropped.
    [[nodiscard]] bool ignoring(const Server&, const irc::Source& who, unsigned what) const;

    // ── what the windows show ──────────────────────────────────────────
    std::vector<Ignore>      ignores;        ///< the Ignore list
    IgnoreCounts             ignored{};      ///< what it has dropped
    std::vector<std::string> friends;        ///< the Friends list (notify)
    std::vector<FriendSeen>  friends_seen;   ///< where they are
    std::vector<Mention>     mention_log;    ///< the Mentions window
    std::vector<std::string> urls;           ///< the URL Grabber, oldest first
    bool                     grab_urls = true;
    std::size_t              max_urls = 500;
    std::size_t              max_mentions = 500;

    // ── reading ────────────────────────────────────────────────────────
    [[nodiscard]] std::span<const Session> sessions() const noexcept { return sessions_; }
    [[nodiscard]] std::span<const Server> servers() const noexcept { return servers_; }
    [[nodiscard]] const Session* session(SessionId) const noexcept;
    [[nodiscard]] const Server* server(ServerId) const noexcept;
    [[nodiscard]] Server* server(ServerId) noexcept;
    [[nodiscard]] const Session* find(ServerId, std::string_view name) const noexcept;
    [[nodiscard]] SessionId focused() const noexcept { return focused_; }
    [[nodiscard]] std::uint64_t rev() const noexcept { return rev_; }

    /// The formats text events print with (the Text Events window edits them).
    [[nodiscard]] std::vector<EventFormat>& formats() noexcept { return formats_; }
    [[nodiscard]] const std::vector<EventFormat>& formats() const noexcept { return formats_; }
    /// Extra words that highlight, besides your nick.
    std::vector<std::string> highlight_words;
    std::size_t scrollback = 2000;
    std::chrono::seconds lag_interval{30};
    bool color_nicks = true;   ///< messages show the sender in their nick colour
    std::vector<Ev> muted;     ///< events not printed (Preferences: hide joins and parts ...)

private:
    struct In;   // one incoming message, with where it came from
    using Handler = void (Client::*)(In&);

    Session* session_mut(SessionId) noexcept;
    Session* find_mut(ServerId, std::string_view name) noexcept;
    Session& open(Server&, Kind, std::string_view name);
    Session& server_tab(Server&);
    /// where a reply to the user goes: the focused session if it's on this
    /// server, else the server tab
    Session& front(Server&);

    void print(Session&, Ev, std::vector<std::string> args, Time at, Activity = Activity::data, bool hilight = false);
    void print_server(Server&, std::string_view text, Time at);
    [[nodiscard]] bool mentions(const Server&, std::string_view text) const;
    void sort_members(const Server&, Session&) const;
    Member* member(Session&, std::string_view nick, const Server&) noexcept;
    void touch(Session&) noexcept;
    [[nodiscard]] std::string shown_nick(std::string_view nick) const {
        return color_nicks ? colored_nick(nick) : std::string{nick};
    }

    void send(In&, std::string line);

    // registration and the message handlers
    void on_cap(In&);
    void on_authenticate(In&);
    void on_ping(In&);
    void on_pong(In&);
    void on_privmsg(In&);
    void on_notice(In&);
    void on_join(In&);
    void on_part(In&);
    void on_quit(In&);
    void on_kick(In&);
    void on_nick(In&);
    void on_topic(In&);
    void on_mode(In&);
    void on_away(In&);
    void on_account(In&);
    void on_chghost(In&);
    void on_invite(In&);
    void on_error(In&);
    void on_numeric(In&, int n);
    void registered(In&);
    void grab(std::string_view text);
    void log_mention(const Server&, std::string_view where, std::string_view who, std::string_view text, Time at);
    void friend_state(Server&, std::string_view nick, bool online, Time at);
    void watch_friends(Server&, Effects& out, Time now);

    std::vector<Server>  servers_;
    std::vector<Session> sessions_;
    std::vector<EventFormat> formats_;
    SessionId focused_{};
    std::uint32_t next_server_ = 1, next_session_ = 1;
    std::uint64_t rev_ = 0;
};

// ── helpers the UI shares ───────────────────────────────────────────────

/// Split a long message into chunks that fit one PRIVMSG (on a space where
/// possible, never inside a UTF-8 sequence).
[[nodiscard]] std::vector<std::string> split_message(std::string_view text, std::size_t max_bytes);
/// "2026-10-14T10:02:11.123Z" (IRCv3 server-time)
[[nodiscard]] std::optional<Time> parse_server_time(std::string_view s);

}  // namespace ircpp::core
