#pragma once
// ircpp/irc/message.hpp — one IRC protocol line, as a value
//
//   @time=2026-10-14T10:02:11.000Z;msgid=abc :alice!~a@host PRIVMSG #ircpp :hello there
//   └─ tags ────────────────────────────┘ └─ source ───────┘ └ command ┘ └ params ─────┘
//
// parse() never throws: a malformed line is a ParseError, carried in a
// std::expected. Tag values are unescaped on the way in and escaped on the
// way out (IRCv3 message-tags), so a Message holds plain text throughout.
//
//   auto m = irc::parse(line);
//   if (m && m->command == "PRIVMSG") use(m->param(0), m->trailing());
//
//   send(irc::Message{"PRIVMSG", {"#ircpp", "hi"}}.str());

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ircpp::irc {

// ── the source (prefix) ─────────────────────────────────────────────────

/// `nick!user@host`, or a bare server name. Parsing keeps the raw text, so a
/// server name with a dot round-trips untouched.
struct Source {
    std::string nick, user, host;

    [[nodiscard]] static constexpr Source parse(std::string_view s) {
        Source out;
        const auto at = s.find('@');
        if (at != std::string_view::npos) { out.host = s.substr(at + 1); s = s.substr(0, at); }
        const auto bang = s.find('!');
        if (bang != std::string_view::npos) { out.user = s.substr(bang + 1); s = s.substr(0, bang); }
        out.nick = s;
        return out;
    }
    [[nodiscard]] constexpr bool empty() const noexcept { return nick.empty() && user.empty() && host.empty(); }
    /// a server, not a user: no user@host and a dot in the name
    [[nodiscard]] constexpr bool is_server() const noexcept {
        return user.empty() && host.empty() && nick.find('.') != std::string::npos;
    }
    /// "user@host", what most events show
    [[nodiscard]] std::string userhost() const {
        if (user.empty() && host.empty()) return {};
        return user + '@' + host;
    }
    [[nodiscard]] std::string str() const {
        std::string s = nick;
        if (!user.empty()) (s += '!') += user;
        if (!host.empty()) (s += '@') += host;
        return s;
    }
    friend constexpr bool operator==(const Source&, const Source&) = default;
};

// ── tags ────────────────────────────────────────────────────────────────

struct Tag {
    std::string key, value;
    friend constexpr bool operator==(const Tag&, const Tag&) = default;
};

/// IRCv3 tag-value escaping: `\:` `;`, `\s` space, `\\`, `\r`, `\n`.
[[nodiscard]] constexpr std::string unescape_tag(std::string_view v) {
    std::string out;
    out.reserve(v.size());
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (v[i] != '\\') { out += v[i]; continue; }
        if (++i == v.size()) break;   // a lone trailing backslash is dropped
        switch (v[i]) {
            case ':': out += ';'; break;
            case 's': out += ' '; break;
            case 'r': out += '\r'; break;
            case 'n': out += '\n'; break;
            default:  out += v[i]; break;   // "\\" and any unknown escape
        }
    }
    return out;
}
[[nodiscard]] constexpr std::string escape_tag(std::string_view v) {
    std::string out;
    out.reserve(v.size());
    for (const char c : v) {
        switch (c) {
            case ';':  out += "\\:"; break;
            case ' ':  out += "\\s"; break;
            case '\\': out += "\\\\"; break;
            case '\r': out += "\\r"; break;
            case '\n': out += "\\n"; break;
            default:   out += c; break;
        }
    }
    return out;
}

// ── the message ─────────────────────────────────────────────────────────

enum class ParseError : std::uint8_t {
    empty,          ///< nothing but whitespace
    no_command,     ///< tags or a source, then nothing
    bad_command,    ///< neither letters nor a three-digit numeric
};

[[nodiscard]] constexpr std::string_view describe(ParseError e) noexcept {
    switch (e) {
        case ParseError::empty:       return "empty line";
        case ParseError::no_command:  return "no command";
        case ParseError::bad_command: return "malformed command";
    }
    return "?";
}

struct Message {
    std::vector<Tag>         tags;
    Source                   source;
    std::string              command;   ///< upper case ("PRIVMSG"), or a numeric ("001")
    std::vector<std::string> params;

    Message() = default;
    Message(std::string cmd, std::vector<std::string> ps = {})
        : command(std::move(cmd)), params(std::move(ps)) {}

    /// The i-th parameter, "" past the end: handlers read optional params
    /// without a bounds dance.
    [[nodiscard]] std::string_view param(std::size_t i) const noexcept {
        return i < params.size() ? std::string_view{params[i]} : std::string_view{};
    }
    /// The last parameter: the free text of most commands.
    [[nodiscard]] std::string_view trailing() const noexcept {
        return params.empty() ? std::string_view{} : std::string_view{params.back()};
    }
    [[nodiscard]] std::optional<std::string_view> tag(std::string_view key) const noexcept {
        const auto it = std::ranges::find(tags, key, &Tag::key);
        if (it == tags.end()) return std::nullopt;
        return std::string_view{it->value};
    }
    /// 001..999 for a numeric reply, nothing for a named command
    [[nodiscard]] std::optional<int> numeric() const noexcept {
        if (command.size() != 3) return std::nullopt;
        int n = 0;
        const auto [p, ec] = std::from_chars(command.data(), command.data() + 3, n);
        if (ec != std::errc{} || p != command.data() + 3) return std::nullopt;
        return n;
    }
    [[nodiscard]] bool is(std::string_view cmd) const noexcept { return command == cmd; }

    /// The wire form, without the trailing CRLF. The last parameter gets a
    /// ':' when it needs one (empty, has a space, or starts with ':').
    [[nodiscard]] std::string str() const {
        std::string out;
        if (!tags.empty()) {
            out += '@';
            for (bool first = true; const Tag& t : tags) {
                if (!std::exchange(first, false)) out += ';';
                out += t.key;
                if (!t.value.empty()) (out += '=') += escape_tag(t.value);
            }
            out += ' ';
        }
        if (!source.empty()) ((out += ':') += source.str()) += ' ';
        out += command;
        for (std::size_t i = 0; i < params.size(); ++i) {
            const std::string& p = params[i];
            out += ' ';
            const bool last = i + 1 == params.size();
            if (last && (p.empty() || p.front() == ':' || p.find(' ') != std::string::npos)) out += ':';
            out += p;
        }
        return out;
    }

    friend bool operator==(const Message&, const Message&) = default;
};

namespace detail {
[[nodiscard]] constexpr std::string_view next_word(std::string_view& s) noexcept {
    const auto sp = s.find(' ');
    const std::string_view w = s.substr(0, sp);
    s = sp == std::string_view::npos ? std::string_view{} : s.substr(sp + 1);
    while (!s.empty() && s.front() == ' ') s.remove_prefix(1);
    return w;
}
[[nodiscard]] constexpr char upper(char c) noexcept { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c; }
}  // namespace detail

/// One line from the server (CR/LF already stripped, or not: both are
/// tolerated). Commands are upper-cased; numerics stay digits.
[[nodiscard]] inline std::expected<Message, ParseError> parse(std::string_view line) {
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.remove_suffix(1);
    while (!line.empty() && line.front() == ' ') line.remove_prefix(1);
    if (line.empty()) return std::unexpected(ParseError::empty);

    Message m;
    if (line.front() == '@') {
        std::string_view tags = detail::next_word(line).substr(1);
        while (!tags.empty()) {
            const auto semi = tags.find(';');
            const std::string_view t = tags.substr(0, semi);
            tags = semi == std::string_view::npos ? std::string_view{} : tags.substr(semi + 1);
            if (t.empty()) continue;
            const auto eq = t.find('=');
            m.tags.push_back({std::string{t.substr(0, eq)},
                              eq == std::string_view::npos ? std::string{} : unescape_tag(t.substr(eq + 1))});
        }
    }
    if (!line.empty() && line.front() == ':') m.source = Source::parse(detail::next_word(line).substr(1));

    const std::string_view cmd = detail::next_word(line);
    if (cmd.empty()) return std::unexpected(ParseError::no_command);
    const bool numeric = cmd.size() == 3 && std::ranges::all_of(cmd, [](char c) { return c >= '0' && c <= '9'; });
    const bool word = std::ranges::all_of(cmd, [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); });
    if (!numeric && !word) return std::unexpected(ParseError::bad_command);
    m.command.reserve(cmd.size());
    for (const char c : cmd) m.command += detail::upper(c);

    while (!line.empty()) {
        if (line.front() == ':') { m.params.emplace_back(line.substr(1)); break; }
        m.params.emplace_back(detail::next_word(line));
    }
    return m;
}

}  // namespace ircpp::irc
