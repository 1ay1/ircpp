#pragma once
// ircpp/core/emoji.hpp — :shortcodes: as you send them
//
//   expand_shortcodes("ship it :rocket: :+1:")   -> "ship it 🚀 👍"
//   shortcodes_starting("roc")                    -> {"rocket", ...}  (Tab completion)
//
// The names are the ones chat apps share (GitHub, Slack, Discord), so what
// your fingers know works here. Only a known name between two colons is
// swapped: "12:30:45", "C:\path:" and links are left alone.

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ircpp::core {

struct Shortcode {
    std::string_view name, emoji;
};

inline constexpr std::array shortcodes{
    Shortcode{"+1", "\U0001F44D"}, Shortcode{"-1", "\U0001F44E"}, Shortcode{"100", "\U0001F4AF"},
    Shortcode{"angry", "\U0001F620"}, Shortcode{"astonished", "\U0001F632"}, Shortcode{"balloon", "\U0001F388"},
    Shortcode{"beer", "\U0001F37A"}, Shortcode{"beers", "\U0001F37B"}, Shortcode{"bell", "\U0001F514"},
    Shortcode{"blush", "\U0001F60A"}, Shortcode{"bomb", "\U0001F4A3"}, Shortcode{"book", "\U0001F4D6"},
    Shortcode{"boom", "\U0001F4A5"}, Shortcode{"brain", "\U0001F9E0"}, Shortcode{"broken_heart", "\U0001F494"},
    Shortcode{"bug", "\U0001F41B"}, Shortcode{"bulb", "\U0001F4A1"}, Shortcode{"cake", "\U0001F370"},
    Shortcode{"calendar", "\U0001F4C5"}, Shortcode{"cat", "\U0001F431"}, Shortcode{"check", "\u2714\uFE0F"},
    Shortcode{"checkered_flag", "\U0001F3C1"}, Shortcode{"clap", "\U0001F44F"}, Shortcode{"clock", "\U0001F570\uFE0F"},
    Shortcode{"coffee", "\u2615"}, Shortcode{"computer", "\U0001F4BB"}, Shortcode{"confused", "\U0001F615"},
    Shortcode{"cookie", "\U0001F36A"}, Shortcode{"cool", "\U0001F192"}, Shortcode{"crossed_fingers", "\U0001F91E"},
    Shortcode{"cry", "\U0001F622"}, Shortcode{"crystal_ball", "\U0001F52E"}, Shortcode{"dog", "\U0001F436"},
    Shortcode{"eyes", "\U0001F440"}, Shortcode{"exploding_head", "\U0001F92F"}, Shortcode{"facepalm", "\U0001F926"},
    Shortcode{"fire", "\U0001F525"}, Shortcode{"fist", "\u270A"}, Shortcode{"flushed", "\U0001F633"},
    Shortcode{"frowning", "\U0001F626"}, Shortcode{"gear", "\u2699\uFE0F"}, Shortcode{"ghost", "\U0001F47B"},
    Shortcode{"gift", "\U0001F381"}, Shortcode{"grimacing", "\U0001F62C"}, Shortcode{"grin", "\U0001F601"},
    Shortcode{"grinning", "\U0001F600"}, Shortcode{"hammer", "\U0001F528"}, Shortcode{"handshake", "\U0001F91D"},
    Shortcode{"heart", "\u2764\uFE0F"}, Shortcode{"heart_eyes", "\U0001F60D"}, Shortcode{"hourglass", "\u231B"},
    Shortcode{"hugs", "\U0001F917"}, Shortcode{"hushed", "\U0001F62F"}, Shortcode{"innocent", "\U0001F607"},
    Shortcode{"joy", "\U0001F602"}, Shortcode{"key", "\U0001F511"}, Shortcode{"kiss", "\U0001F48B"},
    Shortcode{"laughing", "\U0001F606"}, Shortcode{"link", "\U0001F517"}, Shortcode{"lock", "\U0001F512"},
    Shortcode{"mag", "\U0001F50D"}, Shortcode{"mask", "\U0001F637"}, Shortcode{"medal", "\U0001F3C5"},
    Shortcode{"memo", "\U0001F4DD"}, Shortcode{"metal", "\U0001F918"}, Shortcode{"moneybag", "\U0001F4B0"},
    Shortcode{"moon", "\U0001F319"}, Shortcode{"muscle", "\U0001F4AA"}, Shortcode{"nerd", "\U0001F913"},
    Shortcode{"neutral_face", "\U0001F610"}, Shortcode{"no", "\u274C"}, Shortcode{"ok", "\U0001F197"},
    Shortcode{"ok_hand", "\U0001F44C"}, Shortcode{"open_mouth", "\U0001F62E"}, Shortcode{"package", "\U0001F4E6"},
    Shortcode{"partying_face", "\U0001F973"}, Shortcode{"penguin", "\U0001F427"}, Shortcode{"pensive", "\U0001F614"},
    Shortcode{"pizza", "\U0001F355"}, Shortcode{"point_down", "\U0001F447"}, Shortcode{"point_left", "\U0001F448"},
    Shortcode{"point_right", "\U0001F449"}, Shortcode{"point_up", "\u261D\uFE0F"}, Shortcode{"poop", "\U0001F4A9"},
    Shortcode{"pray", "\U0001F64F"}, Shortcode{"pushpin", "\U0001F4CC"}, Shortcode{"question", "\u2753"},
    Shortcode{"rage", "\U0001F621"}, Shortcode{"rainbow", "\U0001F308"}, Shortcode{"raised_hands", "\U0001F64C"},
    Shortcode{"recycle", "\u267B\uFE0F"}, Shortcode{"relaxed", "\u263A\uFE0F"}, Shortcode{"relieved", "\U0001F60C"},
    Shortcode{"robot", "\U0001F916"}, Shortcode{"rocket", "\U0001F680"}, Shortcode{"rofl", "\U0001F923"},
    Shortcode{"rolling_eyes", "\U0001F644"}, Shortcode{"rose", "\U0001F339"}, Shortcode{"rotating_light", "\U0001F6A8"},
    Shortcode{"salute", "\U0001FAE1"}, Shortcode{"scream", "\U0001F631"}, Shortcode{"see_no_evil", "\U0001F648"},
    Shortcode{"shrug", "\U0001F937"}, Shortcode{"skull", "\U0001F480"}, Shortcode{"sleeping", "\U0001F634"},
    Shortcode{"sleepy", "\U0001F62A"}, Shortcode{"slightly_smiling_face", "\U0001F642"}, Shortcode{"smile", "\U0001F604"},
    Shortcode{"smiley", "\U0001F603"}, Shortcode{"smirk", "\U0001F60F"}, Shortcode{"snake", "\U0001F40D"},
    Shortcode{"sob", "\U0001F62D"}, Shortcode{"sparkles", "\u2728"}, Shortcode{"star", "\u2B50"},
    Shortcode{"star_struck", "\U0001F929"}, Shortcode{"stuck_out_tongue", "\U0001F61B"}, Shortcode{"sun", "\u2600\uFE0F"},
    Shortcode{"sunglasses", "\U0001F60E"}, Shortcode{"sweat", "\U0001F613"}, Shortcode{"sweat_smile", "\U0001F605"},
    Shortcode{"tada", "\U0001F389"}, Shortcode{"tea", "\U0001F375"}, Shortcode{"thinking", "\U0001F914"},
    Shortcode{"thumbsdown", "\U0001F44E"}, Shortcode{"thumbsup", "\U0001F44D"}, Shortcode{"tired_face", "\U0001F62B"},
    Shortcode{"trophy", "\U0001F3C6"}, Shortcode{"unamused", "\U0001F612"}, Shortcode{"upside_down", "\U0001F643"},
    Shortcode{"v", "\u270C\uFE0F"}, Shortcode{"warning", "\u26A0\uFE0F"}, Shortcode{"wave", "\U0001F44B"},
    Shortcode{"weary", "\U0001F629"}, Shortcode{"white_check_mark", "\u2705"}, Shortcode{"wink", "\U0001F609"},
    Shortcode{"worried", "\U0001F61F"}, Shortcode{"wrench", "\U0001F527"}, Shortcode{"x", "\u274C"},
    Shortcode{"yawning_face", "\U0001F971"}, Shortcode{"yum", "\U0001F60B"}, Shortcode{"zap", "\u26A1"},
    Shortcode{"zany_face", "\U0001F92A"}, Shortcode{"zipper_mouth", "\U0001F910"}, Shortcode{"zzz", "\U0001F4A4"},
};

/// The emoji a shortcode names (without its colons), else empty.
[[nodiscard]] constexpr std::string_view emoji_for(std::string_view name) noexcept {
    for (const Shortcode& s : shortcodes)
        if (s.name == name) return s.emoji;
    return {};
}

/// Every :name: that is a known shortcode swapped for its emoji. A name is
/// letters, digits, '_', '+' and '-'; a colon that doesn't start a known one
/// stays as it is.
[[nodiscard]] inline std::string expand_shortcodes(std::string_view text) {
    const auto name_char = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '+' || c == '-';
    };
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size();) {
        if (text[i] == ':') {
            std::size_t e = i + 1;
            while (e < text.size() && name_char(text[e])) ++e;
            // not part of a word on the left ("abc:smile:" stays), a known name
            const bool word_left = i > 0 && name_char(text[i - 1]);
            if (!word_left && e < text.size() && text[e] == ':' && e > i + 1)
                if (const std::string_view em = emoji_for(text.substr(i + 1, e - i - 1)); !em.empty()) {
                    out += em;
                    i = e + 1;
                    continue;
                }
        }
        out += text[i++];
    }
    return out;
}

/// The shortcodes starting with `prefix`, for Tab: ":roc" -> ":rocket:".
[[nodiscard]] inline std::vector<std::string> shortcodes_starting(std::string_view prefix) {
    std::vector<std::string> v;
    for (const Shortcode& s : shortcodes)
        if (s.name.starts_with(prefix)) v.push_back(":" + std::string{s.name} + ":");
    return v;
}

}  // namespace ircpp::core
