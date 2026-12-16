#pragma once
// ircpp/core/thread.hpp — who a channel message is talking to
//
// IRC has no threads. People answer each other by starting a line with the
// other's nick ("alice: try /reconnect", "alice, yes", "@alice yes"), and in a
// busy channel three such conversations run through each other. These find
// that address, so the chat can tie an answer to what it answers and follow
// one conversation through the rest.

#include "log.hpp"
#include "model.hpp"

#include <ircpp/irc/casemap.hpp>
#include <ircpp/irc/format.hpp>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ircpp::core {

/// The word a line opens by addressing ("alice" of "alice: …", "alice, …",
/// "@alice …", "alice:" alone), whoever it names; else none.
[[nodiscard]] inline std::optional<std::string_view> address_word(std::string_view plain) {
    std::size_t i = 0;
    while (i < plain.size() && plain[i] == ' ') ++i;
    const bool at = i < plain.size() && plain[i] == '@';
    if (at) ++i;
    std::size_t j = i;
    while (j < plain.size() && plain[j] != ' ' && plain[j] != ':' && plain[j] != ',') ++j;
    if (j == i || j - i > 64) return std::nullopt;
    // "alice:" / "alice," then a space or the end; "@alice" then a space or the end
    const bool sep = j < plain.size() && (plain[j] == ':' || plain[j] == ',');
    if (!at && !sep) return std::nullopt;
    const std::size_t after = sep ? j + 1 : j;
    if (after < plain.size() && plain[after] != ' ') return std::nullopt;   // "http://", "12:30"
    return plain.substr(i, j - i);
}

/// The nick a line opens by addressing, if it is one of `known` (the
/// channel's members) and not `sender`, spelled as in `known`.
[[nodiscard]] inline std::optional<std::string> addressed_to(std::string_view plain, const std::vector<std::string>& known,
                                                             std::string_view sender, const irc::CaseMap& cm) {
    const auto word = address_word(plain);
    if (!word || cm.equal(*word, sender)) return std::nullopt;
    for (const std::string& k : known)
        if (cm.equal(k, *word)) return k;
    return std::nullopt;
}
/// The same against a channel's members.
[[nodiscard]] inline std::optional<std::string> addressed_to(std::string_view plain, const std::vector<Member>& members,
                                                             std::string_view sender, const irc::CaseMap& cm) {
    const auto word = address_word(plain);
    if (!word || cm.equal(*word, sender)) return std::nullopt;
    for (const Member& m : members)
        if (cm.equal(m.nick, *word)) return m.nick;
    return std::nullopt;
}

/// The line `abs` answers when it is addressed to `to`: the last thing `to`
/// said before it (within `reach` lines), else none.
[[nodiscard]] inline std::optional<std::size_t> answered_line(const Session& s, std::size_t abs, std::string_view to,
                                                              const irc::CaseMap& cm, std::size_t reach = 300) {
    if (abs <= s.first_line) return std::nullopt;
    const std::size_t lo = abs > s.first_line + reach ? abs - reach : s.first_line;
    for (std::size_t n = abs; n-- > lo;) {
        const Line& l = s.lines[n - s.first_line];
        if ((is_talk(l.ev) || is_action(l.ev)) && cm.equal(l.nick, to)) return n;
    }
    return std::nullopt;
}

/// Is `abs` the very next thing said after `prev` (nothing anyone said in
/// between)? Then an answer needs no quote: it's right under what it answers.
[[nodiscard]] inline bool right_after(const Session& s, std::size_t prev, std::size_t abs) {
    for (std::size_t n = prev + 1; n < abs; ++n) {
        const Line& l = s.lines[n - s.first_line];
        if (is_talk(l.ev) || is_action(l.ev)) return false;
    }
    return true;
}

}  // namespace ircpp::core
