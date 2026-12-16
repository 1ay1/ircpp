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

#include <functional>
#include <regex>
#include <span>
#include <string_view>
#include <unordered_map>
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

    // ── IRCv3: the modern parts ────────────────────────────────────────
    /// Tell the others in a channel or query that you are typing
    /// ("active", "paused" or "done"; nothing without message-tags).
    [[nodiscard]] Effects typing(SessionId, std::string_view state);
    /// React to line `abs` (an absolute line number) with an emoji; again
    /// with the same emoji takes it back.
    [[nodiscard]] Effects react(SessionId, std::size_t abs, std::string_view emoji);
    /// Delete one of your messages (draft/message-redaction).
    [[nodiscard]] Effects redact(SessionId, std::size_t abs);
    /// Ask for older history (CHATHISTORY BEFORE), when the server keeps it.
    [[nodiscard]] Effects load_older(SessionId);
    /// The next message sent answers this msgid (+draft/reply). Cleared by the send.
    std::string reply_to_next;
    /// What a server lets us do with this session.
    [[nodiscard]] bool can_reply(SessionId) const;       ///< message-tags
    [[nodiscard]] bool can_redact(SessionId) const;      ///< draft/message-redaction
    [[nodiscard]] bool has_history(SessionId) const;     ///< chathistory
    /// The line with this msgid in a session (nullptr: none kept).
    [[nodiscard]] const Line* by_msgid(SessionId, std::string_view msgid) const;
    bool send_typing = true;     ///< let others see you typing
    bool fetch_history = true;   ///< fetch missed messages on join (chathistory)
    bool auto_reconnect = true;  ///< a dropped connection comes back by itself (with backoff)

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
    bool quiet_meta = false;   ///< joins, parts, nick and mode changes don't light up a tab

    // ── what people used to write scripts for ──────────────────────────
    /// Go away after this long without you (typing here, or the computer
    /// telling the program you're at it: user_active); 0: never.
    std::chrono::minutes away_after{0};
    std::string away_message = "I'm away from the keyboard";
    bool away_reply = false;       ///< while away, tell each person who writes privately, once
    int  rejoin_after = -1;        ///< kicked: join again after this many seconds (-1: don't)
    bool join_on_invite = false;   ///< an invite joins the channel
    bool regain_nick = true;       ///< registered under another nick: take yours back when it frees up
    int  smart_filter = 0;         ///< minutes: joins, parts and quits only of people who talked this recently (0: all)
    std::vector<std::string> hide_containing;    ///< messages with any of these (a word, or /regex/) aren't shown
    std::vector<std::string> no_highlight_from;  ///< nicks (bots) whose messages never highlight
    bool strip_colors = false;     ///< others' colours and formatting are dropped
    bool shortcodes = true;        ///< :rocket: becomes 🚀 as you send it
    bool answer_ctcp = true;       ///< answer VERSION, PING, TIME ... (off: stay quiet)
    std::string version_text;      ///< the VERSION answer ("": ircpp's own)
    /// Your own CTCP answers: request -> command run on the server tab
    /// (%s who asked, %d the whole request, %t the time).
    std::vector<std::pair<std::string, std::string>> ctcp_replies;
    /// Per-conversation attention: "network/name" (lowercase) -> level.
    std::vector<std::pair<std::string, Level>> levels;
    [[nodiscard]] Level level(const Session&) const;
    [[nodiscard]] static std::string level_key(std::string_view network, std::string_view name);
    /// Every line printed live (not history) goes here too: the program's log.
    std::function<void(const Server&, const Session&, const Line&)> on_log;
    /// A channel or query opened: its last lines from the log (where the
    /// server won't send history), shown before anything new.
    std::function<std::vector<Line>(const Server&, const Session&, const std::vector<EventFormat>& formats)> backlog;
    /// You're here (a key, the mouse, the computer in use): back from an
    /// automatic away.
    [[nodiscard]] Effects user_active(Time now);
    /// The last thing this nick was seen doing, on this server (/seen).
    struct Seen { Time at; std::string what; };
    [[nodiscard]] const Seen* last_seen(ServerId, std::string_view nick) const;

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
    void on_batch(In&);
    void on_tagmsg(In&);
    void on_redact(In&);
    void on_markread(In&);
    void on_setname(In&);
    void on_rename(In&);
    void on_standard_reply(In&);
    void on_chathistory(In&);
    void on_numeric(In&, int n);
    void registered(In&);
    /// Line `l`'s session and the line, by target and msgid.
    Line* find_line(Server&, std::string_view target, std::string_view msgid, Session** where = nullptr);
    void merge_history(Session&);
    Effects request_history(Server&, Session&, std::string_view how);
    void grab(std::string_view text);
    void log_mention(const Server&, std::string_view where, std::string_view who, std::string_view text, Time at);
    void friend_state(Server&, std::string_view nick, bool online, Time at);
    void watch_friends(Server&, Effects& out, Time now);
    void after_motd(Server&, Effects& out, Time now);
    void saw(const Server&, std::string_view nick, std::string what, Time at);
    void spoke(const Server&, std::string_view chan, std::string_view nick, Time at);
    [[nodiscard]] bool smart_hidden(const Server&, const Session&, Ev, const std::vector<std::string>& args, Time at) const;
    [[nodiscard]] bool hidden_text(std::string_view text) const;
    [[nodiscard]] bool never_highlights(const Server&, std::string_view nick) const;
    void answer_ctcp_request(In&, std::string_view command, std::string_view args);

    std::vector<Server>  servers_;
    std::vector<Session> sessions_;
    std::vector<EventFormat> formats_;
    SessionId focused_{};
    std::uint32_t next_server_ = 1, next_session_ = 1;
    std::uint64_t rev_ = 0;
    const irc::Message* current_ = nullptr;   ///< the message being handled (its tags go on the lines it prints)
    bool history_ = false;                    ///< ... and it is part of a CHATHISTORY batch
    Effects outbox_;                          ///< what focus() wants sent (MARKREAD), out with the next tick
    Time last_active_{};                      ///< you, last (auto-away)
    bool internal_ = false;                   ///< input() run by the client itself (connect commands, CTCP replies)
    std::unordered_map<std::string, Seen> seen_;     ///< "server nick" -> what they did last
    std::unordered_map<std::string, Time> spoke_;    ///< "server #chan nick" -> when they last talked (smart filter)
    mutable std::vector<std::string> hide_key_;      ///< hide_containing, as the patterns below were built from
    mutable std::vector<std::regex>  hide_re_;
};

// ── helpers the UI shares ───────────────────────────────────────────────

/// Split a long message into chunks that fit one PRIVMSG (on a space where
/// possible, never inside a UTF-8 sequence).
[[nodiscard]] std::vector<std::string> split_message(std::string_view text, std::size_t max_bytes);
/// "2026-10-14T10:02:11.123Z" (IRCv3 server-time)
[[nodiscard]] std::optional<Time> parse_server_time(std::string_view s);
[[nodiscard]] std::string format_server_time(Time t);
/// A message-tag value, escaped (\: for ;, \s for space ...).
[[nodiscard]] std::string escape_tag(std::string_view v);

}  // namespace ircpp::core
