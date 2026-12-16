#pragma once
// ircpp/core/log.hpp — a conversation as a log file keeps it
//
// One line per message, tab separated, plain text (no colour codes), in
// local time so it reads well in any editor or grep:
//
//   2026-10-14 10:02:11	<@alice>	is the build green?
//   2026-10-14 10:02:40	*	bob looks
//   2026-10-14 10:03:02	-->	carol (c@host) joined #ircpp
//
// parse_log_line() reads one back, so a tab opened again starts with its
// last lines (messages and actions as themselves, the rest as quiet lines).

#include "model.hpp"

#include <ircpp/irc/format.hpp>

#include <cstdio>
#include <ctime>
#include <optional>
#include <string>
#include <string_view>

namespace ircpp::core {

/// Messages that someone said (logged as <nick>).
[[nodiscard]] constexpr bool is_talk(Ev e) noexcept {
    return e == Ev::chan_message || e == Ev::chan_msg_hilight || e == Ev::private_message || e == Ev::your_message;
}
[[nodiscard]] constexpr bool is_action(Ev e) noexcept {
    return e == Ev::chan_action || e == Ev::chan_action_hilight || e == Ev::private_action || e == Ev::your_action;
}

/// The line as the log keeps it (no newline).
[[nodiscard]] inline std::string log_line(const Line& l) {
    const std::time_t tt = Clock::to_time_t(l.at);
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &tt);
#else
    localtime_r(&tt, &tm);
#endif
    char when[32];
    std::strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", &tm);
    const std::size_t tab = l.text.find('\t');
    std::string left = irc::strip_irc(tab == std::string::npos ? std::string_view{} : std::string_view{l.text}.substr(0, tab));
    std::string right = irc::strip_irc(tab == std::string::npos ? std::string_view{l.text} : std::string_view{l.text}.substr(tab + 1));
    for (std::string* s : {&left, &right}) for (char& c : *s) if (c == '\t' || c == '\n' || c == '\r') c = ' ';
    if (is_talk(l.ev)) left = "<" + left + ">";
    else if (is_action(l.ev)) left = "*";
    return std::string{when} + "\t" + left + "\t" + right;
}

/// A logged line read back (marked as history), else none.
[[nodiscard]] inline std::optional<Line> parse_log_line(std::string_view s, const std::vector<EventFormat>& formats) {
    if (!s.empty() && s.back() == '\r') s.remove_suffix(1);
    const std::size_t t1 = s.find('\t');
    if (t1 == std::string_view::npos) return std::nullopt;
    const std::size_t t2 = s.find('\t', t1 + 1);
    if (t2 == std::string_view::npos) return std::nullopt;
    std::tm tm{};
    const std::string when{s.substr(0, t1)};
    if (std::sscanf(when.c_str(), "%d-%d-%d %d:%d:%d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min, &tm.tm_sec) != 6)
        return std::nullopt;
    tm.tm_year -= 1900;
    tm.tm_mon -= 1;
    tm.tm_isdst = -1;
    const std::time_t tt = std::mktime(&tm);
    if (tt == static_cast<std::time_t>(-1)) return std::nullopt;
    const std::string_view left = s.substr(t1 + 1, t2 - t1 - 1), right = s.substr(t2 + 1);
    const auto fmt = [&](Ev e) -> const std::string& { return formats[static_cast<std::size_t>(e)].format; };
    Line l;
    l.at = Clock::from_time_t(tt);
    l.history = true;
    if (left.size() >= 2 && left.front() == '<' && left.back() == '>') {
        std::string_view who = left.substr(1, left.size() - 2);
        std::string mode;
        while (!who.empty() && std::string_view{"~&@%+"}.find(who.front()) != std::string_view::npos && who.size() > 1) {
            if (mode.empty()) mode = who.front();
            who.remove_prefix(1);
        }
        l.ev = Ev::chan_message;
        l.nick = who;
        l.text = format_event(fmt(l.ev), {std::string{who}, std::string{right}, mode});
    } else if (left == "*") {
        const std::size_t sp = right.find(' ');
        l.ev = Ev::chan_action;
        l.nick = right.substr(0, sp);
        l.text = format_event(fmt(l.ev), {l.nick, sp == std::string_view::npos ? std::string{} : std::string{right.substr(sp + 1)}, ""});
    } else {
        l.ev = Ev::generic;
        l.text = format_event(fmt(l.ev), {"\x03" "30" + std::string{left} + "\x0f", std::string{right}});
    }
    return l;
}

}  // namespace ircpp::core
