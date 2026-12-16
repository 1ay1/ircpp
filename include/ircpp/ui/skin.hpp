#pragma once
// ircpp/ui/skin.hpp — themes
//
// A theme is split the way GTK2 split it:
//
//   * an ENGINE draws the controls (the shape of a button, a check box, a
//     scrollbar, a tab, a menu item). Engines are code: one `switch` arm per
//     control in controls.hpp / menu.hpp / listview.hpp.
//   * a SKIN is data: which engine, the colour scheme (light and dark) and
//     a few metrics. Most new themes are just a new Skin in skins() — a
//     colour scheme on an existing engine, the way Clearlooks-Olive or
//     Human were colour schemes on the Clearlooks engine.
//
// Engines:
//
//   clearlooks  GTK2's GNOME 2 look: bevelled gradient buttons with dark
//               rounded borders, white check boxes with a dark tick, boxed
//               notebook tabs, the tinted scrollbar slider with steppers,
//               etched separators, yellow tooltips.
//   adwaita     the flatter GTK3-era look: thin borders, accent-filled
//               checks, underlined tabs, plain scrollbars.
//
// shade() is the engines' colour arithmetic (ge_shade_color): scale a
// colour's lightness and saturation in HLS. Every derived colour comes from
// the scheme through it, so a scheme of eight colours is a whole theme.

#include "palette.hpp"

#include <algorithm>
#include <cmath>
#include <span>
#include <string_view>

namespace ircpp::ui {

/// The theme colours, named after GTK's colour scheme keys.
struct Chrome {
    Rgb bg;          ///< bg_color: windows, dialogs, the menu bar, buttons
    Rgb fg;          ///< fg_color
    Rgb base;        ///< base_color: entries, lists, menus
    Rgb text;        ///< text_color
    Rgb selected_bg; ///< selected_bg_color: the accent
    Rgb selected_fg; ///< selected_fg_color
    Rgb borders;     ///< frames, rules
    Rgb dim;         ///< insensitive text, dim labels
    Rgb tooltip_bg;
    Rgb tooltip_fg;
    Rgb destructive; ///< .destructive-action
    Rgb throttle;    ///< the throttle meter
};

/// ge_shade_color: lightness and saturation times k, in HLS.
[[nodiscard]] inline Rgb shade(Rgb c, float k) {
    float r = c.c0, g = c.c1, b = c.c2;
    const float mx = std::max({r, g, b}), mn = std::min({r, g, b});
    float l = (mx + mn) / 2, s = 0, h = 0;
    if (mx != mn) {
        const float d = mx - mn;
        s = l <= 0.5f ? d / (mx + mn) : d / (2 - mx - mn);
        if (r == mx) h = (g - b) / d;
        else if (g == mx) h = 2 + (b - r) / d;
        else h = 4 + (r - g) / d;
        h *= 60;
        if (h < 0) h += 360;
    }
    l = std::clamp(l * k, 0.0f, 1.0f);
    s = std::clamp(s * k, 0.0f, 1.0f);
    if (s == 0) return Rgb{l, l, l, c.a};
    const float m2 = l <= 0.5f ? l * (1 + s) : l + s - l * s, m1 = 2 * l - m2;
    const auto ch = [&](float hue) {
        hue = std::fmod(hue + 360.0f, 360.0f);
        if (hue < 60) return m1 + (m2 - m1) * hue / 60;
        if (hue < 180) return m2;
        if (hue < 240) return m1 + (m2 - m1) * (240 - hue) / 60;
        return m1;
    };
    return Rgb{ch(h + 120), ch(h), ch(h - 120), c.a};
}

enum class Engine { clearlooks, adwaita };

struct Skin {
    std::string_view id;      ///< the name in settings and on the command line
    std::string_view name;    ///< what the theme menu shows
    Engine engine = Engine::clearlooks;
    Chrome light{}, dark{};
    float radius = 3;         ///< buttons, entries, tabs
    float control_h = 27;     ///< buttons, entries, combos (logical px)
    float scrollbar_w = 15;   ///< classic scrollbars
    float check_size = 13;    ///< check and radio indicators
    bool  colorize_scrollbar = true;   ///< clearlooks: the slider in the accent
};

/// Every theme ircpp knows, the default first.
[[nodiscard]] inline std::span<const Skin> skins() {
    static const Skin all[] = {
        {.id = "clearlooks", .name = "Clearlooks (GTK2)", .engine = Engine::clearlooks,
         .light = {.bg = hex(0xedeceb), .fg = hex(0x000000), .base = hex(0xffffff), .text = hex(0x1a1a1a),
                   .selected_bg = hex(0x86abd9), .selected_fg = hex(0xffffff), .borders = hex(0x9d9a97),
                   .dim = hex(0x9b9895), .tooltip_bg = hex(0xf5f5b5), .tooltip_fg = hex(0x000000),
                   .destructive = hex(0xc01c28), .throttle = hex(0xe5a50a)},
         .dark = {.bg = hex(0x3c3b37), .fg = hex(0xeeeeec), .base = hex(0x2a2a28), .text = hex(0xeeeeec),
                  .selected_bg = hex(0x5d7fae), .selected_fg = hex(0xffffff), .borders = hex(0x23221f),
                  .dim = hex(0x8a8884), .tooltip_bg = hex(0x2b2b28), .tooltip_fg = hex(0xeeeeec),
                  .destructive = hex(0xc01c28), .throttle = hex(0xe5a50a)}},
        {.id = "adwaita", .name = "Adwaita (GTK3)", .engine = Engine::adwaita,
         .light = {.bg = hex(0xf6f5f4), .fg = hex(0x2e3436), .base = hex(0xffffff), .text = hex(0x000000),
                   .selected_bg = hex(0x3584e4), .selected_fg = hex(0xffffff), .borders = hex(0xcdc7c2),
                   .dim = hex(0x929595), .tooltip_bg = hex(0xf6f5f4), .tooltip_fg = hex(0x2e3436),
                   .destructive = hex(0xc01c28), .throttle = hex(0xe5a50a)},
         .dark = {.bg = hex(0x353535), .fg = hex(0xeeeeec), .base = hex(0x2d2d2d), .text = hex(0xffffff),
                  .selected_bg = hex(0x15539e), .selected_fg = hex(0xffffff), .borders = hex(0x1b1b1b),
                  .dim = hex(0x919190), .tooltip_bg = hex(0x353535), .tooltip_fg = hex(0xeeeeec),
                  .destructive = hex(0xc01c28), .throttle = hex(0xe5a50a)},
         .radius = 3, .control_h = 25, .scrollbar_w = 14, .check_size = 13, .colorize_scrollbar = false},
    };
    return all;
}

/// The theme called `id`, else the default.
[[nodiscard]] inline const Skin& find_skin(std::string_view id) {
    for (const Skin& s : skins())
        if (s.id == id) return s;
    return skins().front();
}

}  // namespace ircpp::ui
