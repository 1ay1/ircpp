#pragma once
// app/tool_state.hpp — the windows the menus open, and what they remember
//
// Each tool is one window: the Raw Log, the Channel List, Preferences ...
// It is open while its Tool is in ToolsState::open; its window id is
// window_of(tool). What it shows comes from the client (lists, ignores,
// friends ...) or, for its own controls, from ToolsState.

#include <ircpp/core/model.hpp>
#include <ircpp/net/link.hpp>
#include <ircpp/ui.hpp>

#include <array>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ircpp::app {

using namespace ircpp::ui;

enum class Tool : std::uint8_t {
    about, raw_log, url_grabber, mentions, channel_list, ban_list, friends, ignore_list,
    jump_to, char_chart, prompt, preferences, text_events, keys, edit_list, plugins, dcc_chat, transfers,
    message, bouncer,
    count_
};

inline constexpr std::uint64_t tool_window_base = 100;

[[nodiscard]] constexpr std::uint64_t window_of(Tool t) noexcept { return tool_window_base + static_cast<std::uint64_t>(t); }
[[nodiscard]] constexpr std::optional<Tool> tool_of(std::uint64_t w) noexcept {
    if (w < tool_window_base || w >= tool_window_base + static_cast<std::uint64_t>(Tool::count_)) return std::nullopt;
    return static_cast<Tool>(w - tool_window_base);
}

/// What the one-line prompt is asking for.
enum class Ask : std::uint8_t { join, nick, add_friend, add_ignore, save_text, save_urls, save_raw, save_list, away, topic, search };

struct PromptState {
    Ask         ask = Ask::join;
    std::string title, label, value;
    core::SessionId session{};          ///< where the answer goes
};

/// A message box: one text, an OK.
struct MessageState {
    std::string title, text;
};

/// "Stay online": the window's view, which entry has the caret, and the
/// check that's talking to a bouncer (or a network) right now.
struct BouncerSetup {
    ui::StayOnline v{};
    int row = -1;                  ///< the entry with the caret ("bnc-entry" i)
    enum class Goal : std::uint8_t { none, login, persist, add } goal = Goal::none;
    int gen = 0;                   ///< the probe's generation (its subscription's key)
    std::shared_ptr<net::Link> link;
    core::Time started{}, edited{}, last_line{};
    bool dirty = false;            ///< typed since the last check
    std::string sig;               ///< what the last check was for
    // what the probe has seen
    bool soju = false, znc = false, persist = false;
    bool welcomed = false, listing = false, done = false;
    std::string batch;             ///< soju's bouncer-networks batch
    std::vector<std::string> found;    ///< networks the bouncer is on
    std::vector<std::string> todo;     ///< lines to send once in (BOUNCER ADDNETWORK ...)
    std::size_t answered = 0;
    std::vector<std::string> add_errors;
    int znc_borders = 0;
    std::string probe_nick;
    std::string why;               ///< why the last probe failed
};

/// One protocol line, for the Raw Log.
struct RawEntry {
    core::ServerId server{};
    bool           out = false;
    std::string    text;
};

struct ToolsState {
    std::vector<Tool> open;             ///< in the order they opened

    // Raw Log: every server's lines, the newest last
    std::deque<RawEntry> raw;
    core::ServerId raw_server{};
    ScrollState    raw_scroll{};

    // URL Grabber and Mentions
    int         url_sel = -1;
    ScrollState url_scroll{};
    int         mention_sel = -1;
    ScrollState mention_scroll{};

    // About: which page (0 About, 1 Credits, 2 License), the License's scroll
    int         about_page = 0;
    ScrollState about_scroll{};

    // Channel List
    core::ServerId   cl_server{};
    ChannelListState cl{};
    std::vector<int> cl_rows;           ///< shown row -> index in the server's listing
    std::string      cl_built;          ///< what the rows were built from (rev + filter)

    // Ban List
    core::SessionId  bl_session{};
    std::array<bool, 4> bl_modes{true, false, false, false};   ///< bans, exempts, invites, quiets
    std::vector<int> bl_sel;
    ScrollState      bl_scroll{};
    std::vector<std::pair<char, std::string>> bl_rows;          ///< shown row -> (mode, mask)

    // Friends, Ignore list, Plugins, DCC
    int fr_sel = -1, ig_sel = -1, plugin_sel = -1, dcc_sel = -1;

    // Jump To
    JumpToState jump{};

    // the prompt and the message box
    PromptState  prompt{};
    MessageState message{};

    // Search Text: what was searched for, and the view line found last
    std::string search;
    int         search_line = -1;

    // Preferences
    PrefsState prefs{};
    std::string theme_before;   ///< the theme a Theme dropdown preview will go back to (empty: none)

    // Connect to a Bouncer
    BouncerSetup bnc{};

    // Text Events, Keyboard Shortcuts
    TextEventsState te{};
    KeysState       keys{};

    // the Settings menu's lists: which one is open, and every saved one
    std::string   el_which;
    EditListState el{};
    std::vector<std::pair<std::string, std::vector<std::vector<std::string>>>> lists;

    // written by the views: the caret positions of the tools' entries
    mutable std::vector<float> jump_xs, prompt_xs, cl_xs, pref_xs, te_xs, el_xs;
    mutable std::array<std::vector<float>, 7> bnc_xs{};
};

}  // namespace ircpp::app
