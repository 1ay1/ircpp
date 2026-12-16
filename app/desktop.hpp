#pragma once
// app/desktop.hpp — the few things ircpp asks of the desktop
//
//   open_url("https://...")       the default browser (open / xdg-open)
//   notify("alice on #ircpp", "ircpp: hi")   a desktop notification
//
// Both start a helper program and return at once; a thread reaps it.

#include <spawn.h>
#include <sys/wait.h>

#include <string>
#include <string_view>
#include <thread>
#include <vector>

extern char** environ;

namespace ircpp::app::desktop {

namespace detail {
/// Run argv[0] with argv, detached: nothing waits on it but a reaper.
inline bool spawn(std::vector<std::string> argv) {
    std::vector<char*> args;
    for (std::string& a : argv) args.push_back(a.data());
    args.push_back(nullptr);
    pid_t pid = 0;
    if (posix_spawnp(&pid, args[0], nullptr, nullptr, args.data(), environ) != 0) return false;
    std::thread([pid] { int st = 0; (void)waitpid(pid, &st, 0); }).detach();
    return true;
}

/// A string as an AppleScript literal.
[[nodiscard]] inline std::string applescript_quote(std::string_view s) {
    std::string out = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        out += c == '\n' || c == '\r' ? ' ' : c;
    }
    return out + "\"";
}

/// Drop IRC formatting codes, so a notification shows plain text.
[[nodiscard]] inline std::string plain(std::string_view s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == 0x03) {   // colour: up to two digits, a comma, two more
            for (int k = 0; k < 2 && i + 1 < s.size() && s[i + 1] >= '0' && s[i + 1] <= '9'; ++k) ++i;
            if (i + 2 < s.size() && s[i + 1] == ',' && s[i + 2] >= '0' && s[i + 2] <= '9') {
                ++i;
                for (int k = 0; k < 2 && i + 1 < s.size() && s[i + 1] >= '0' && s[i + 1] <= '9'; ++k) ++i;
            }
            continue;
        }
        if (c == 0x02 || c == 0x0f || c == 0x16 || c == 0x1d || c == 0x1e || c == 0x1f || c == 0x11) continue;
        out += static_cast<char>(c);
    }
    return out;
}
}  // namespace detail

/// Only links a browser should open: no "file:", no shell surprises.
[[nodiscard]] inline bool openable(std::string_view url) {
    return url.starts_with("http://") || url.starts_with("https://") || url.starts_with("www.") ||
           url.starts_with("irc://") || url.starts_with("ircs://");
}

/// Show a folder in the file manager.
inline bool open_folder(std::string path) {
#if defined(__APPLE__)
    return detail::spawn({"open", std::move(path)});
#else
    return detail::spawn({"xdg-open", std::move(path)});
#endif
}

inline bool open_url(std::string url) {
    if (!openable(url)) return false;
    if (url.starts_with("www.")) url.insert(0, "https://");
#if defined(__APPLE__)
    return detail::spawn({"open", std::move(url)});
#else
    return detail::spawn({"xdg-open", std::move(url)});
#endif
}

inline bool notify(std::string_view title, std::string_view body) {
    const std::string t = detail::plain(title), b = detail::plain(body);
#if defined(__APPLE__)
    return detail::spawn({"osascript", "-e",
                          "display notification " + detail::applescript_quote(b) + " with title " +
                              detail::applescript_quote(t)});
#else
    return detail::spawn({"notify-send", "--app-name=ircpp", t, b});
#endif
}

}  // namespace ircpp::app::desktop
