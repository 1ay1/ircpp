// src/core/settings.cpp — reading and writing ircpp.conf (see settings.hpp)

#include <ircpp/core/settings.hpp>

#include <charconv>
#include <cstdlib>
#include <format>
#include <fstream>
#include <ranges>
#include <sstream>
#include <system_error>

namespace ircpp::core {

namespace {

[[nodiscard]] std::string_view trim(std::string_view s) noexcept {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

[[nodiscard]] bool as_bool(std::string_view v) noexcept { return v == "true" || v == "1" || v == "yes" || v == "on"; }

template <class T>
void as_number(std::string_view v, T& out) noexcept {
    T x{};
    if (const auto [p, ec] = std::from_chars(v.data(), v.data() + v.size(), x); ec == std::errc{}) out = x;
}

[[nodiscard]] constexpr std::string_view yn(bool b) noexcept { return b ? "true" : "false"; }

}  // namespace

std::filesystem::path config_dir() {
    if (const char* x = std::getenv("XDG_CONFIG_HOME"); x != nullptr && *x != '\0') return std::filesystem::path{x} / "ircpp";
    if (const char* h = std::getenv("HOME"); h != nullptr && *h != '\0') return std::filesystem::path{h} / ".config" / "ircpp";
    return std::filesystem::current_path() / ".ircpp";
}

NetworkConfig with_identity(NetworkConfig n, const UserInfo& u) {
    if (n.use_global_identity || n.nick.empty()) {
        n.nick = u.nick1;
        n.nick2 = u.nick2;
        n.user = u.user;
        n.realname = u.realname;
    }
    return n;
}

std::string to_text(const Settings& s) {
    std::string out = "# ircpp settings: one key = value per line; keys repeat for lists\n\n";
    const auto kv = [&](std::string_view k, std::string_view v) { out += std::format("{} = {}\n", k, v); };
    out += "[user]\n";
    kv("nick", s.user.nick1);
    kv("nick2", s.user.nick2);
    kv("nick3", s.user.nick3);
    kv("user", s.user.user);
    kv("realname", s.user.realname);
    out += "\n[ui]\n";
    kv("skip_network_list", yn(s.skip_network_list));
    kv("favourites_only", yn(s.favourites_only));
    kv("dark", yn(s.dark));
    if (!s.theme.empty()) kv("theme", s.theme);
    kv("tree", yn(s.tree));
    kv("userlist", yn(s.userlist));
    kv("topicbar", yn(s.topicbar));
    kv("menubar", yn(s.menubar));
    kv("pane_left", std::format("{}", s.pane_left));
    kv("pane_right", std::format("{}", s.pane_right));
    for (const NetworkConfig& n : s.networks) {
        out += "\n[network]\n";
        kv("name", n.name);
        kv("host", n.host);
        kv("port", std::to_string(n.port));
        kv("tls", yn(n.tls));
        kv("verify_tls", yn(n.verify_tls));
        kv("favourite", yn(n.favourite));
        kv("autoconnect", yn(n.autoconnect));
        kv("global_identity", yn(n.use_global_identity));
        if (!n.use_global_identity) {
            kv("nick", n.nick);
            kv("nick2", n.nick2);
            kv("user", n.user);
            kv("realname", n.realname);
        }
        if (!n.password.empty()) kv("password", n.password);
        if (!n.sasl_user.empty()) kv("sasl_user", n.sasl_user);
        if (!n.sasl_password.empty()) kv("sasl_password", n.sasl_password);
        if (n.quit_message != NetworkConfig{}.quit_message) kv("quit_message", n.quit_message);
        if (!n.bouncer.empty()) kv("bouncer", n.bouncer);
        for (const std::string& a : n.autojoin) kv("autojoin", a);
        for (const std::string& c : n.commands) kv("command", c);
    }
    const auto defaults = default_text_events();
    for (const EventFormat& f : s.formats) {
        const auto d = std::ranges::find(defaults, f.name, &EventFormat::name);
        if (d != defaults.end() && d->format == f.format) continue;
        out += "\n[event]\n";
        kv("name", f.name);
        kv("format", f.format);
    }
    for (const Ignore& i : s.ignores) {
        out += "\n[ignore]\n";
        kv("mask", i.mask);
        kv("what", std::to_string(i.what));
    }
    if (!s.friends.empty()) {
        out += "\n[friends]\n";
        for (const std::string& f : s.friends) kv("nick", f);
    }
    if (!s.prefs.empty()) {
        out += "\n[prefs]\n";
        for (const auto& [k, v] : s.prefs) kv(k, v);
    }
    for (const auto& [name, rows] : s.lists) {
        out += "\n[list]\n";
        kv("name", name);
        for (const std::string& r : rows) kv("row", r);
    }
    return out;
}

Settings from_text(std::string_view text) {
    Settings s;
    enum class Sec { none, user, ui, network, event, ignore, friends, prefs, list } sec = Sec::none;
    std::string event_name;
    for (auto raw : std::views::split(text, '\n')) {
        const std::string_view line = trim(std::string_view{raw.begin(), raw.end()});
        if (line.empty() || line.front() == '#' || line.front() == ';') continue;
        if (line.front() == '[') {
            const std::string_view name = line.substr(1, line.find(']') - 1);
            sec = name == "user" ? Sec::user : name == "ui" ? Sec::ui : name == "network" ? Sec::network
                : name == "event" ? Sec::event : name == "ignore" ? Sec::ignore : name == "friends" ? Sec::friends
                : name == "prefs" ? Sec::prefs : name == "list" ? Sec::list : Sec::none;
            if (sec == Sec::ignore) s.ignores.emplace_back();
            if (sec == Sec::list) s.lists.emplace_back();
            if (sec == Sec::network) {
                NetworkConfig n;
                n.nick.clear();   // unset until the file says otherwise
                s.networks.push_back(std::move(n));
            }
            continue;
        }
        const auto eq = line.find('=');
        if (eq == std::string_view::npos) continue;
        const std::string_view k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
        switch (sec) {
            case Sec::user:
                if (k == "nick") s.user.nick1 = v;
                else if (k == "nick2") s.user.nick2 = v;
                else if (k == "nick3") s.user.nick3 = v;
                else if (k == "user") s.user.user = v;
                else if (k == "realname") s.user.realname = v;
                break;
            case Sec::ui:
                if (k == "skip_network_list") s.skip_network_list = as_bool(v);
                else if (k == "favourites_only") s.favourites_only = as_bool(v);
                else if (k == "dark") s.dark = as_bool(v);
                else if (k == "theme") s.theme = std::string{v};
                else if (k == "tree") s.tree = as_bool(v);
                else if (k == "userlist") s.userlist = as_bool(v);
                else if (k == "topicbar") s.topicbar = as_bool(v);
                else if (k == "menubar") s.menubar = as_bool(v);
                else if (k == "pane_left") as_number(v, s.pane_left);
                else if (k == "pane_right") as_number(v, s.pane_right);
                break;
            case Sec::network: {
                NetworkConfig& n = s.networks.back();
                if (k == "name") n.name = v;
                else if (k == "host") n.host = v;
                else if (k == "port") as_number(v, n.port);
                else if (k == "tls") n.tls = as_bool(v);
                else if (k == "verify_tls") n.verify_tls = as_bool(v);
                else if (k == "favourite") n.favourite = as_bool(v);
                else if (k == "autoconnect") n.autoconnect = as_bool(v);
                else if (k == "global_identity") n.use_global_identity = as_bool(v);
                else if (k == "nick") n.nick = v;
                else if (k == "nick2") n.nick2 = v;
                else if (k == "user") n.user = v;
                else if (k == "realname") n.realname = v;
                else if (k == "password") n.password = v;
                else if (k == "sasl_user") n.sasl_user = v;
                else if (k == "sasl_password") n.sasl_password = v;
                else if (k == "quit_message") n.quit_message = v;
                else if (k == "bouncer") n.bouncer = v;
                else if (k == "autojoin") n.autojoin.emplace_back(v);
                else if (k == "command") n.commands.emplace_back(v);
                break;
            }
            case Sec::event:
                if (k == "name") event_name = v;
                else if (k == "format" && !event_name.empty()) s.formats.push_back({event_name, std::string{v}, {}});
                break;
            case Sec::ignore:
                if (k == "mask") s.ignores.back().mask = v;
                else if (k == "what") as_number(v, s.ignores.back().what);
                break;
            case Sec::friends:
                if (k == "nick" && !v.empty()) s.friends.emplace_back(v);
                break;
            case Sec::prefs:
                s.prefs.emplace_back(std::string{k}, std::string{v});
                break;
            case Sec::list:
                if (k == "name") s.lists.back().first = v;
                else if (k == "row") s.lists.back().second.emplace_back(v);
                break;
            case Sec::none: break;
        }
    }
    for (NetworkConfig& n : s.networks)
        if (n.nick.empty()) n.nick = NetworkConfig{}.nick;
    std::erase_if(s.ignores, [](const Ignore& i) { return i.mask.empty(); });
    // the formats: the defaults, with the file's changes laid over them
    std::vector<EventFormat> formats = default_text_events();
    for (const EventFormat& f : s.formats)
        if (auto it = std::ranges::find(formats, f.name, &EventFormat::name); it != formats.end()) it->format = f.format;
    s.formats = std::move(formats);
    return s;
}

std::expected<Settings, std::string> load_settings(const std::filesystem::path& file) {
    std::error_code ec;
    if (!std::filesystem::exists(file, ec)) {
        Settings s;
        s.formats = default_text_events();
        return s;
    }
    std::ifstream in{file, std::ios::binary};
    if (!in) return std::unexpected(std::format("can't read {}", file.string()));
    std::ostringstream ss;
    ss << in.rdbuf();
    return from_text(ss.str());
}

std::expected<void, std::string> save_settings(const Settings& s, const std::filesystem::path& file) {
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    if (ec) return std::unexpected(std::format("can't create {}: {}", file.parent_path().string(), ec.message()));
    const std::filesystem::path tmp = file.string() + ".tmp";
    {
        std::ofstream out{tmp, std::ios::binary | std::ios::trunc};
        if (!out) return std::unexpected(std::format("can't write {}", tmp.string()));
        out << to_text(s);
        if (!out.flush()) return std::unexpected(std::format("can't write {}", tmp.string()));
    }
    std::filesystem::permissions(tmp, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
                                 std::filesystem::perm_options::replace, ec);   // it can hold passwords
    std::filesystem::rename(tmp, file, ec);
    if (ec) return std::unexpected(std::format("can't replace {}: {}", file.string(), ec.message()));
    return {};
}

}  // namespace ircpp::core
