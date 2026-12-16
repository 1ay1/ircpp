#pragma once
// ircpp/core/settings.hpp — what ircpp remembers between runs
//
// One plain-text file, ~/.config/ircpp/ircpp.conf (or $XDG_CONFIG_HOME):
//
//   [user]
//   nick = ircpp
//   [ui]
//   skip_network_list = false
//   [network]
//   name = Libera.Chat
//   host = irc.libera.chat
//   port = 6697
//   autojoin = #ircpp
//   autojoin = #secret hunter2
//
// Keys repeat for lists; unknown keys are kept out of the way, not errors,
// so an older ircpp reads a newer file. Saving writes a temporary file and
// renames it over the old one, so a crash never leaves half a file.

#include "model.hpp"

#include <expected>
#include <filesystem>
#include <string>
#include <vector>

namespace ircpp::core {

struct UserInfo {
    std::string nick1 = "ircpp", nick2 = "ircpp_", nick3 = "ircpp__";
    std::string user = "ircpp", realname = "ircpp user";
    friend bool operator==(const UserInfo&, const UserInfo&) = default;
};

struct Settings {
    UserInfo user;
    std::vector<NetworkConfig> networks;
    bool  skip_network_list = false;
    bool  favourites_only = false;
    bool  dark = false;
    std::string theme;               ///< the look (a ui skin id); empty: the default
    bool  tree = true;               ///< the channel switcher: tree, or tabs
    bool  userlist = true, topicbar = true, menubar = true;
    float pane_left = 150, pane_right = 140;
    std::vector<EventFormat> formats;   ///< only the changed ones are saved
    std::vector<Ignore> ignores;
    std::vector<std::string> friends;
    /// the Preferences window's values, "Page/Label" = value (only what was changed)
    std::vector<std::pair<std::string, std::string>> prefs;
    /// the Settings menu's lists (Auto Replace, User Commands ...): name -> rows, cells tab separated
    std::vector<std::pair<std::string, std::vector<std::string>>> lists;
    friend bool operator==(const Settings&, const Settings&) = default;
};

/// Where the settings live: $XDG_CONFIG_HOME/ircpp, else ~/.config/ircpp.
[[nodiscard]] std::filesystem::path config_dir();

/// Read a settings file. A missing file is not an error: it's the defaults.
[[nodiscard]] std::expected<Settings, std::string> load_settings(const std::filesystem::path& file);
[[nodiscard]] std::expected<void, std::string> save_settings(const Settings& s, const std::filesystem::path& file);

/// The same, as text (what the file holds): for tests and for the curious.
[[nodiscard]] std::string to_text(const Settings& s);
[[nodiscard]] Settings from_text(std::string_view text);

/// A network's effective identity: its own, or the global one.
[[nodiscard]] NetworkConfig with_identity(NetworkConfig n, const UserInfo& u);

}  // namespace ircpp::core
