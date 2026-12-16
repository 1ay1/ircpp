#pragma once
// app/logger.hpp — conversations saved to disk, and read back
//
//   <folder>/<network>/<#channel or nick>.log    (plain text, see core/log.hpp)
//
// The client hands every live line to write(); a channel or query opened
// again asks tail() for its last lines. Files stay open (flushed per line)
// so a busy channel doesn't reopen its file for every message.

#include <ircpp/core/log.hpp>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ircpp::app {

class Logger {
public:
    bool        on = true;
    bool        server_tabs = false;   ///< the server tab too (the MOTD, notices ...)
    std::size_t backlog = 50;          ///< lines shown when a tab opens (0: none)

    /// The folder, "~/" allowed; empty: the platform's usual place.
    void set_folder(std::string_view f) {
        const std::filesystem::path p = f.empty() ? default_folder() : expand(f);
        if (p == folder_) return;
        folder_ = p;
        files_.clear();
    }
    [[nodiscard]] const std::filesystem::path& folder() const noexcept { return folder_; }

    [[nodiscard]] static std::filesystem::path default_folder() {
        if (const char* x = std::getenv("XDG_DATA_HOME"); x && *x) return std::filesystem::path{x} / "ircpp" / "logs";
        const char* home = std::getenv("HOME");
        const std::filesystem::path h = home ? home : ".";
#if defined(__APPLE__)
        return h / "Library" / "Logs" / "ircpp";
#else
        return h / ".local" / "share" / "ircpp" / "logs";
#endif
    }

    /// Where a conversation's log is.
    [[nodiscard]] std::filesystem::path path_of(std::string_view network, std::string_view name) const {
        return folder_ / safe(network.empty() ? "network" : network) / (safe(name.empty() ? "server" : name, true) + ".log");
    }
    [[nodiscard]] std::filesystem::path path_of(const core::Server& srv, const core::Session& s) const {
        return path_of(srv.cfg.name, s.kind == core::Kind::server ? std::string_view{"server"} : std::string_view{s.name});
    }

    void write(const core::Server& srv, const core::Session& s, const core::Line& l) {
        if (!on || folder_.empty() || l.history || (s.kind == core::Kind::server && !server_tabs)) return;
        const std::filesystem::path p = path_of(srv, s);
        std::FILE* f = file(p);
        if (f == nullptr) return;
        const std::string line = core::log_line(l) + "\n";
        std::fwrite(line.data(), 1, line.size(), f);
        std::fflush(f);
    }

    /// The last `backlog` lines of a conversation's log, oldest first.
    [[nodiscard]] std::vector<core::Line> tail(const core::Server& srv, const core::Session& s,
                                               const std::vector<core::EventFormat>& formats) const {
        std::vector<core::Line> out;
        if (!on || backlog == 0 || folder_.empty()) return out;
        std::FILE* f = std::fopen(path_of(srv, s).string().c_str(), "rb");
        if (f == nullptr) return out;
        // the end of the file is enough: 400 bytes a line is generous
        const long want = static_cast<long>(std::min<std::size_t>(backlog * 400, 1 << 20));
        std::fseek(f, 0, SEEK_END);
        const long size = std::ftell(f);
        const long from = size > want ? size - want : 0;
        std::fseek(f, from, SEEK_SET);
        std::string buf(static_cast<std::size_t>(size - from), '\0');
        buf.resize(std::fread(buf.data(), 1, buf.size(), f));
        std::fclose(f);
        std::size_t start = 0;
        if (from > 0) start = buf.find('\n') == std::string::npos ? buf.size() : buf.find('\n') + 1;   // a cut line
        std::vector<std::string_view> lines;
        for (std::size_t i = start; i < buf.size();) {
            const std::size_t e = std::min(buf.find('\n', i), buf.size());
            if (e > i) lines.emplace_back(buf.data() + i, e - i);
            i = e + 1;
        }
        const std::size_t first = lines.size() > backlog ? lines.size() - backlog : 0;
        for (std::size_t i = first; i < lines.size(); ++i)
            if (auto l = core::parse_log_line(lines[i], formats)) out.push_back(std::move(*l));
        return out;
    }

private:
    struct Close { void operator()(std::FILE* f) const noexcept { if (f) std::fclose(f); } };
    std::filesystem::path folder_ = default_folder();
    std::unordered_map<std::string, std::unique_ptr<std::FILE, Close>> files_;

    [[nodiscard]] static std::filesystem::path expand(std::string_view s) {
        std::string p{s};
        if (p.starts_with("~/") || p == "~")
            if (const char* home = std::getenv("HOME")) p = std::string{home} + p.substr(1);
        return p;
    }
    /// A name as a file name: no separators or control characters, and a
    /// channel's name in lower case (the same channel, the same file).
    [[nodiscard]] static std::string safe(std::string_view s, bool fold = false) {
        std::string out;
        for (const char c : s) {
            const unsigned char u = static_cast<unsigned char>(c);
            if (u < 0x20 || c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') out += '_';
            else out += fold && c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
        }
        if (out == "." || out == "..") out = "_" + out;
        return out;
    }
    std::FILE* file(const std::filesystem::path& p) {
        const std::string key = p.string();
        if (const auto it = files_.find(key); it != files_.end()) return it->second.get();
        if (files_.size() >= 64) files_.clear();   // a bound on open files
        std::error_code ec;
        std::filesystem::create_directories(p.parent_path(), ec);
        std::FILE* f = std::fopen(key.c_str(), "ab");
        if (f == nullptr) return nullptr;
        files_.emplace(key, std::unique_ptr<std::FILE, Close>{f});
        return f;
    }
};

}  // namespace ircpp::app
