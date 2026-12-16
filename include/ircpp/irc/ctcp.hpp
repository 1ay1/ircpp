#pragma once
// ircpp/irc/ctcp.hpp — Client-To-Client Protocol, inside PRIVMSG / NOTICE
//
//   \x01ACTION waves\x01   -> {"ACTION", "waves"}
//   \x01VERSION\x01        -> {"VERSION", ""}

#include <optional>
#include <string>
#include <string_view>

namespace ircpp::irc {

inline constexpr char ctcp_delim = '\x01';

struct Ctcp {
    std::string command;   ///< upper case
    std::string args;
};

/// The CTCP in a message's text, if it is one. A missing closing \x01 is
/// tolerated (some clients drop it on long actions).
[[nodiscard]] inline std::optional<Ctcp> parse_ctcp(std::string_view text) {
    if (text.size() < 2 || text.front() != ctcp_delim) return std::nullopt;
    text.remove_prefix(1);
    if (!text.empty() && text.back() == ctcp_delim) text.remove_suffix(1);
    const auto sp = text.find(' ');
    Ctcp c;
    for (const char ch : text.substr(0, sp)) c.command += ch >= 'a' && ch <= 'z' ? static_cast<char>(ch - 32) : ch;
    if (sp != std::string_view::npos) c.args = text.substr(sp + 1);
    if (c.command.empty()) return std::nullopt;
    return c;
}

[[nodiscard]] inline std::string make_ctcp(std::string_view command, std::string_view args = {}) {
    std::string s{ctcp_delim};
    s += command;
    if (!args.empty()) (s += ' ') += args;
    s += ctcp_delim;
    return s;
}

}  // namespace ircpp::irc
