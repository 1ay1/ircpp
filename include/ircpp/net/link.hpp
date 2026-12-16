#pragma once
// ircpp/net/link.hpp — one connection to an IRC server, TCP or TLS
//
// A Link is driven from a worker thread (a jaal stream) and fed from the UI
// thread:
//
//   worker:  link->run(stop, [&](net::Event e) { ... })   // blocks until closed
//   UI:      link->send("PRIVMSG #ircpp :hi");             // any thread, never blocks
//            link->close();                                // any thread
//
// run() resolves, connects (non-blocking, with a timeout), does the TLS
// handshake, then reads lines and writes queued ones until either side
// hangs up. Outgoing lines go through a flood-control bucket, like every
// IRC client's: a burst of 8, then one a second.

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <stop_token>
#include <string>
#include <variant>

namespace ircpp::net {

struct Endpoint {
    std::string   host;
    std::uint16_t port = 6697;
    bool          tls = true;
    bool          verify = true;   ///< check the certificate chain and name
};

namespace ev {
struct Opened { std::string address; };       ///< connected (and TLS done)
struct Line   { std::string text; };          ///< one line, CR/LF stripped
struct Closed { std::string reason; };        ///< the last event of a run
struct Queued { std::size_t waiting; };       ///< the send queue's depth changed
}  // namespace ev

using Event = std::variant<ev::Opened, ev::Line, ev::Closed, ev::Queued>;

/// Whether this build can do TLS (OpenSSL found at configure time).
[[nodiscard]] bool tls_available() noexcept;

class Link {
public:
    explicit Link(Endpoint ep);
    ~Link();
    Link(const Link&) = delete;
    Link& operator=(const Link&) = delete;

    /// Run the connection on this thread until it closes. `emit` gets every
    /// event, Closed last. Call once.
    void run(std::stop_token stop, const std::function<void(Event)>& emit);

    /// Queue a line (without CRLF). Thread-safe; dropped once closed.
    void send(std::string line);
    /// Ask run() to finish: queued lines are flushed first (a QUIT gets out).
    void close();

    [[nodiscard]] const Endpoint& endpoint() const noexcept { return ep_; }

private:
    struct Impl;
    Endpoint ep_;
    std::unique_ptr<Impl> impl_;
};

}  // namespace ircpp::net
