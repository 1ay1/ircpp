#pragma once
// ircpp/irc/isupport.hpp — what this server supports (RPL_ISUPPORT, 005)
//
//   :srv 005 me CHANTYPES=# PREFIX=(qaohv)~&@%+ NETWORK=Libera.Chat :are supported
//
// ISupport folds each 005 into itself and answers the questions the client
// keeps asking: is this a channel, what does '@' rank, which modes take an
// argument. Until a server says otherwise, RFC 1459's defaults hold.

#include "casemap.hpp"
#include "message.hpp"

#include <algorithm>
#include <charconv>
#include <flat_map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ircpp::irc {

/// One of the four CHANMODES classes
enum class ModeKind : unsigned char {
    list,          ///< A: a list (b, e, I): always an argument
    always_arg,    ///< B: always an argument (k)
    set_arg,       ///< C: an argument only when set (l)
    flag,          ///< D: never an argument (n, t, s ...)
    prefix,        ///< a PREFIX mode (o, v ...): a nick argument
};

struct ISupport {
    std::string network;
    CaseMap     casemap{};
    std::string chantypes = "#&";
    std::string prefix_modes = "ov";     ///< ranked, highest first
    std::string prefix_symbols = "@+";   ///< in the same order
    std::string chanmodes_a = "beI", chanmodes_b = "k", chanmodes_c = "l", chanmodes_d = "imnpst";
    int nicklen = 9, topiclen = 0, modes = 3;
    std::flat_map<std::string, std::string> raw;   ///< every token, as sent

    /// Fold one RPL_ISUPPORT reply in: params are "me TOKEN TOKEN ... :are supported".
    void apply(const Message& m) {
        if (m.params.size() < 3) return;
        for (std::size_t i = 1; i + 1 < m.params.size(); ++i) apply_token(m.params[i]);
    }

    void apply_token(std::string_view tok) {
        if (tok.empty()) return;
        if (tok.front() == '-') { raw.erase(std::string{tok.substr(1)}); return; }
        const auto eq = tok.find('=');
        const std::string key{tok.substr(0, eq)};
        const std::string_view val = eq == std::string_view::npos ? std::string_view{} : tok.substr(eq + 1);
        raw.insert_or_assign(key, std::string{val});

        const auto number = [&](int& out) { std::from_chars(val.data(), val.data() + val.size(), out); };
        if (key == "NETWORK") network = val;
        else if (key == "CASEMAPPING") casemap.mapping = casemapping_from(val);
        else if (key == "CHANTYPES") chantypes = val;
        else if (key == "NICKLEN") number(nicklen);
        else if (key == "TOPICLEN") number(topiclen);
        else if (key == "MODES") number(modes);
        else if (key == "PREFIX") {
            // (ov)@+  — empty means no prefixes at all
            const auto close = val.find(')');
            if (val.starts_with('(') && close != std::string_view::npos) {
                prefix_modes = val.substr(1, close - 1);
                prefix_symbols = val.substr(close + 1);
            } else if (val.empty()) {
                prefix_modes.clear();
                prefix_symbols.clear();
            }
        } else if (key == "CHANMODES") {
            std::string_view rest = val;
            std::string* classes[] = {&chanmodes_a, &chanmodes_b, &chanmodes_c, &chanmodes_d};
            for (std::string* c : classes) {
                const auto comma = rest.find(',');
                *c = rest.substr(0, comma);
                rest = comma == std::string_view::npos ? std::string_view{} : rest.substr(comma + 1);
            }
        }
    }

    [[nodiscard]] bool supports(std::string_view key) const { return raw.contains(std::string{key}); }

    [[nodiscard]] bool is_channel(std::string_view name) const noexcept {
        return !name.empty() && chantypes.find(name.front()) != std::string::npos;
    }
    /// 0 is the highest prefix (~ or @), and so on; nothing if `sym` isn't one
    [[nodiscard]] std::optional<std::size_t> rank_of_symbol(char sym) const noexcept {
        const auto i = prefix_symbols.find(sym);
        if (i == std::string::npos) return std::nullopt;
        return i;
    }
    [[nodiscard]] std::optional<char> symbol_for_mode(char mode) const noexcept {
        const auto i = prefix_modes.find(mode);
        if (i == std::string::npos || i >= prefix_symbols.size()) return std::nullopt;
        return prefix_symbols[i];
    }
    [[nodiscard]] ModeKind kind_of(char mode) const noexcept {
        if (prefix_modes.find(mode) != std::string::npos) return ModeKind::prefix;
        if (chanmodes_a.find(mode) != std::string::npos) return ModeKind::list;
        if (chanmodes_b.find(mode) != std::string::npos) return ModeKind::always_arg;
        if (chanmodes_c.find(mode) != std::string::npos) return ModeKind::set_arg;
        return ModeKind::flag;
    }
    [[nodiscard]] bool takes_arg(char mode, bool adding) const noexcept {
        switch (kind_of(mode)) {
            case ModeKind::list:
            case ModeKind::always_arg:
            case ModeKind::prefix:  return true;
            case ModeKind::set_arg: return adding;
            case ModeKind::flag:    return false;
        }
        return false;
    }
    /// Split leading status symbols off a NAMES entry: "@+alice" -> {"@+", "alice"}.
    [[nodiscard]] std::pair<std::string_view, std::string_view> split_prefixes(std::string_view entry) const noexcept {
        std::size_t i = 0;
        while (i < entry.size() && prefix_symbols.find(entry[i]) != std::string::npos) ++i;
        return {entry.substr(0, i), entry.substr(i)};
    }
};

// ── MODE strings ────────────────────────────────────────────────────────

struct ModeChange {
    bool adding = true;
    char mode = 0;
    std::string arg;
    friend bool operator==(const ModeChange&, const ModeChange&) = default;
};

/// "+ov-k alice bob key" with its arguments, one change per mode letter.
[[nodiscard]] inline std::vector<ModeChange> parse_modes(const ISupport& is, std::string_view modes,
                                                         std::span<const std::string> args) {
    std::vector<ModeChange> out;
    bool adding = true;
    std::size_t next = 0;
    for (const char c : modes) {
        if (c == '+' || c == '-') { adding = c == '+'; continue; }
        ModeChange mc{adding, c, {}};
        if (is.takes_arg(c, adding) && next < args.size()) mc.arg = args[next++];
        out.push_back(std::move(mc));
    }
    return out;
}

}  // namespace ircpp::irc
