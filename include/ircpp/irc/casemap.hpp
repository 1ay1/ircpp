#pragma once
// ircpp/irc/casemap.hpp — when two nicks or channels are the same name
//
// IRC compares names case-insensitively, and what "case" means is the
// server's CASEMAPPING (RPL_ISUPPORT): plain ASCII, or rfc1459 where the
// Scandinavian brackets []\~ are the upper case of {}|^.
//
//   irc::CaseMap cm{irc::CaseMapping::rfc1459};
//   cm.equal("Nick[a]", "nick{A}")   // true
//   std::unordered_map<std::string, User, irc::CaseMap::Hash, irc::CaseMap::Equal>

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>

namespace ircpp::irc {

enum class CaseMapping : unsigned char { ascii, rfc1459, strict_rfc1459 };

[[nodiscard]] constexpr CaseMapping casemapping_from(std::string_view token) noexcept {
    if (token == "ascii") return CaseMapping::ascii;
    if (token == "strict-rfc1459") return CaseMapping::strict_rfc1459;
    return CaseMapping::rfc1459;   // the default, and what unknown names get
}

[[nodiscard]] constexpr char fold(char c, CaseMapping m) noexcept {
    if (c >= 'A' && c <= 'Z') return static_cast<char>(c + 32);
    if (m == CaseMapping::ascii) return c;
    switch (c) {
        case '[':  return '{';
        case ']':  return '}';
        case '\\': return '|';
        case '~':  return m == CaseMapping::rfc1459 ? '^' : c;
        default:   return c;
    }
}

struct CaseMap {
    CaseMapping mapping = CaseMapping::rfc1459;

    [[nodiscard]] std::string lower(std::string_view s) const {
        std::string out(s.size(), '\0');
        for (std::size_t i = 0; i < s.size(); ++i) out[i] = fold(s[i], mapping);
        return out;
    }
    [[nodiscard]] constexpr bool equal(std::string_view a, std::string_view b) const noexcept {
        if (a.size() != b.size()) return false;
        for (std::size_t i = 0; i < a.size(); ++i)
            if (fold(a[i], mapping) != fold(b[i], mapping)) return false;
        return true;
    }
    /// strict weak order on folded names (user list sort, tree sort)
    [[nodiscard]] constexpr bool less(std::string_view a, std::string_view b) const noexcept {
        const std::size_t n = a.size() < b.size() ? a.size() : b.size();
        for (std::size_t i = 0; i < n; ++i) {
            const char x = fold(a[i], mapping), y = fold(b[i], mapping);
            if (x != y) return static_cast<unsigned char>(x) < static_cast<unsigned char>(y);
        }
        return a.size() < b.size();
    }
};

}  // namespace ircpp::irc
