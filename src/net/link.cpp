// src/net/link.cpp — POSIX sockets, OpenSSL when available (see link.hpp)

#include <ircpp/net/link.hpp>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <deque>
#include <format>
#include <mutex>
#include <optional>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#error "ircpp's network link is POSIX-only for now"
#endif

#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#if IRCPP_TLS
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>
#endif

namespace ircpp::net {

bool tls_available() noexcept { return IRCPP_TLS != 0; }

namespace {

using steady = std::chrono::steady_clock;

/// An owned file descriptor.
class Fd {
public:
    Fd() = default;
    explicit Fd(int fd) noexcept : fd_(fd) {}
    Fd(Fd&& o) noexcept : fd_(std::exchange(o.fd_, -1)) {}
    Fd& operator=(Fd&& o) noexcept { reset(std::exchange(o.fd_, -1)); return *this; }
    ~Fd() { reset(); }
    void reset(int fd = -1) noexcept { if (fd_ >= 0) ::close(fd_); fd_ = fd; }
    [[nodiscard]] int get() const noexcept { return fd_; }
    [[nodiscard]] explicit operator bool() const noexcept { return fd_ >= 0; }
private:
    int fd_ = -1;
};

void nonblocking(int fd) { ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL, 0) | O_NONBLOCK); }

[[nodiscard]] std::string errno_text(int e = errno) { return std::strerror(e); }

/// What a read or write did.
enum class Io { ok, would_read, would_write, closed, failed };

/// The byte stream under the lines: a plain socket, or TLS over one.
class Stream {
public:
    explicit Stream(Fd fd) : fd_(std::move(fd)) {}
    Stream(const Stream&) = delete;
    Stream& operator=(const Stream&) = delete;
    ~Stream() {
#if IRCPP_TLS
        if (ssl_) { SSL_shutdown(ssl_); SSL_free(ssl_); }
        if (ctx_) SSL_CTX_free(ctx_);
#endif
    }
    [[nodiscard]] int fd() const noexcept { return fd_.get(); }
    [[nodiscard]] bool secure() const noexcept { return secure_; }

#if IRCPP_TLS
    /// Set up TLS; the handshake happens in handshake().
    [[nodiscard]] std::optional<std::string> start_tls(const std::string& host, bool verify) {
        ctx_ = SSL_CTX_new(TLS_client_method());
        if (ctx_ == nullptr) return "TLS: can't create a context";
        SSL_CTX_set_min_proto_version(ctx_, TLS1_2_VERSION);
        SSL_CTX_set_default_verify_paths(ctx_);
        SSL_CTX_set_verify(ctx_, verify ? SSL_VERIFY_PEER : SSL_VERIFY_NONE, nullptr);
        SSL_CTX_set_mode(ctx_, SSL_MODE_ENABLE_PARTIAL_WRITE | SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER);
        ssl_ = SSL_new(ctx_);
        if (ssl_ == nullptr) return "TLS: can't create a session";
        SSL_set_fd(ssl_, fd_.get());
        SSL_set_tlsext_host_name(ssl_, host.c_str());
        if (verify) SSL_set1_host(ssl_, host.c_str());
        secure_ = true;
        return std::nullopt;
    }
    [[nodiscard]] Io handshake(std::string& err) {
        const int r = SSL_connect(ssl_);
        if (r == 1) return Io::ok;
        return tls_status(r, err);
    }
#endif

    [[nodiscard]] Io read(char* buf, std::size_t n, std::size_t& got, std::string& err) {
#if IRCPP_TLS
        if (ssl_) {
            const int r = SSL_read(ssl_, buf, static_cast<int>(n));
            if (r > 0) { got = static_cast<std::size_t>(r); return Io::ok; }
            return tls_status(r, err);
        }
#endif
        const ssize_t r = ::recv(fd_.get(), buf, n, 0);
        if (r > 0) { got = static_cast<std::size_t>(r); return Io::ok; }
        if (r == 0) return Io::closed;
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return Io::would_read;
        err = errno_text();
        return Io::failed;
    }
    [[nodiscard]] Io write(const char* buf, std::size_t n, std::size_t& put, std::string& err) {
#if IRCPP_TLS
        if (ssl_) {
            const int r = SSL_write(ssl_, buf, static_cast<int>(n));
            if (r > 0) { put = static_cast<std::size_t>(r); return Io::ok; }
            return tls_status(r, err);
        }
#endif
#ifdef MSG_NOSIGNAL
        const ssize_t r = ::send(fd_.get(), buf, n, MSG_NOSIGNAL);
#else
        const ssize_t r = ::send(fd_.get(), buf, n, 0);
#endif
        if (r >= 0) { put = static_cast<std::size_t>(r); return Io::ok; }
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return Io::would_write;
        err = errno_text();
        return Io::failed;
    }
    /// bytes TLS already decrypted but we haven't read (poll can't see them)
    [[nodiscard]] bool buffered() const noexcept {
#if IRCPP_TLS
        return ssl_ != nullptr && SSL_pending(ssl_) > 0;
#else
        return false;
#endif
    }

private:
#if IRCPP_TLS
    [[nodiscard]] Io tls_status(int r, std::string& err) {
        switch (SSL_get_error(ssl_, r)) {
            case SSL_ERROR_WANT_READ:   return Io::would_read;
            case SSL_ERROR_WANT_WRITE:  return Io::would_write;
            case SSL_ERROR_ZERO_RETURN: return Io::closed;
            default: {
                const unsigned long e = ERR_get_error();
                // the certificate first: OpenSSL's own text ("certificate verify failed") says less
                if (const long v = SSL_get_verify_result(ssl_); v != X509_V_OK && (SSL_get_verify_mode(ssl_) & SSL_VERIFY_PEER) != 0) {
                    err = std::format("TLS: certificate rejected ({})", X509_verify_cert_error_string(v));
                } else if (e != 0) {
                    char buf[256];
                    ERR_error_string_n(e, buf, sizeof buf);
                    err = std::format("TLS: {}", buf);
                } else {
                    err = r == 0 ? "connection reset" : "TLS: " + errno_text();
                }
                return Io::failed;
            }
        }
    }
    SSL_CTX* ctx_ = nullptr;
    SSL*     ssl_ = nullptr;
#endif
    Fd   fd_;
    bool secure_ = false;
};

}  // namespace

// ── the shared half: what send()/close() touch from other threads ───────

struct Link::Impl {
    std::mutex              mu;
    std::deque<std::string> queue;
    bool                    closing = false;
    bool                    finished = false;
    Fd                      wake_r, wake_w;   ///< a self-pipe: wakes poll() from another thread

    Impl() {
        int p[2];
        if (::pipe(p) == 0) {
            wake_r.reset(p[0]);
            wake_w.reset(p[1]);
            nonblocking(p[0]);
            nonblocking(p[1]);
        }
    }
    void wake() const noexcept {
        const char c = 1;
        [[maybe_unused]] const auto r = ::write(wake_w.get(), &c, 1);
    }
    void drain_wake() const noexcept {
        char buf[64];
        while (::read(wake_r.get(), buf, sizeof buf) > 0) {}
    }
};

Link::Link(Endpoint ep) : ep_(std::move(ep)), impl_(std::make_unique<Impl>()) {}
Link::~Link() = default;

void Link::send(std::string line) {
    {
        std::lock_guard lk{impl_->mu};
        if (impl_->finished || impl_->closing) return;
        impl_->queue.push_back(std::move(line));
    }
    impl_->wake();
}

void Link::close() {
    {
        std::lock_guard lk{impl_->mu};
        impl_->closing = true;
    }
    impl_->wake();
}

// ── the worker half ─────────────────────────────────────────────────────

void Link::run(std::stop_token stop, const std::function<void(Event)>& emit) {
    Impl& im = *impl_;
    std::stop_callback on_stop{stop, [this] { close(); }};
    const auto finish = [&](std::string reason) {
        {
            std::lock_guard lk{im.mu};
            im.finished = true;
            im.queue.clear();
        }
        emit(ev::Closed{std::move(reason)});
    };
    const auto stopping = [&] {
        std::lock_guard lk{im.mu};
        return im.closing;
    };
    /// wait for `events` on the socket (or a wake-up); false on timeout/stop
    const auto wait_for = [&](int fd, short events, int timeout_ms) {
        pollfd p[2] = {{fd, events, 0}, {im.wake_r.get(), POLLIN, 0}};
        const int r = ::poll(p, 2, timeout_ms);
        if (p[1].revents & POLLIN) im.drain_wake();
        return r > 0 && (p[0].revents & (events | POLLERR | POLLHUP)) != 0;
    };

#if !IRCPP_TLS
    if (ep_.tls) return finish("this build has no TLS: use a plain-text port (usually 6667)");
#endif

    // ── resolve and connect ────────────────────────────────────────────
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* res = nullptr;
    const std::string port = std::to_string(ep_.port);
    if (const int rc = ::getaddrinfo(ep_.host.c_str(), port.c_str(), &hints, &res); rc != 0)
        return finish(std::format("can't resolve {}: {}", ep_.host, ::gai_strerror(rc)));
    std::unique_ptr<addrinfo, decltype(&::freeaddrinfo)> addrs{res, &::freeaddrinfo};

    // Happy Eyeballs (RFC 8305): the addresses interleaved by family, a new
    // attempt every 250 ms while earlier ones are still pending, the first
    // to connect wins. A dead IPv6 route costs a quarter second, not 15.
    std::vector<addrinfo*> order;
    {
        std::vector<addrinfo*> v6, v4;
        for (addrinfo* a = res; a != nullptr; a = a->ai_next) (a->ai_family == AF_INET6 ? v6 : v4).push_back(a);
        for (std::size_t i = 0; i < std::max(v6.size(), v4.size()); ++i) {
            if (i < v6.size()) order.push_back(v6[i]);
            if (i < v4.size()) order.push_back(v4[i]);
        }
    }
    struct Attempt { Fd fd; std::string host; };
    std::vector<Attempt> pending;
    Fd sock;
    std::string address, last_error = "no addresses";
    const auto deadline = steady::now() + std::chrono::seconds{15};
    std::size_t next = 0;
    auto next_start = steady::now();
    while (!sock && !stopping() && steady::now() < deadline && (next < order.size() || !pending.empty())) {
        // start the next address when it's due (or nothing is pending)
        if (next < order.size() && (pending.empty() || steady::now() >= next_start)) {
            addrinfo* a = order[next++];
            next_start = steady::now() + std::chrono::milliseconds{250};
            Fd s{::socket(a->ai_family, a->ai_socktype, a->ai_protocol)};
            if (!s) { last_error = errno_text(); continue; }
            nonblocking(s.get());
#ifdef SO_NOSIGPIPE
            const int on = 1;
            ::setsockopt(s.get(), SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
            char host[NI_MAXHOST] = "?";
            ::getnameinfo(a->ai_addr, a->ai_addrlen, host, sizeof host, nullptr, 0, NI_NUMERICHOST);
            if (::connect(s.get(), a->ai_addr, a->ai_addrlen) != 0 && errno != EINPROGRESS) { last_error = errno_text(); continue; }
            pending.push_back({std::move(s), host});
            continue;
        }
        // wait for any of them (or the next start, or a stop)
        std::vector<pollfd> p;
        for (const Attempt& at : pending) p.push_back({at.fd.get(), POLLOUT, 0});
        p.push_back({im.wake_r.get(), POLLIN, 0});
        const auto until = next < order.size() ? std::min(next_start, deadline) : deadline;
        const int wait = static_cast<int>(std::max<long long>(0, std::chrono::duration_cast<std::chrono::milliseconds>(until - steady::now()).count()));
        if (::poll(p.data(), static_cast<nfds_t>(p.size()), wait) < 0 && errno != EINTR) { last_error = errno_text(); break; }
        if (p.back().revents & POLLIN) im.drain_wake();
        for (std::size_t i = pending.size(); i-- > 0;) {
            if ((p[i].revents & (POLLOUT | POLLERR | POLLHUP)) == 0) continue;
            int err = 0;
            socklen_t len = sizeof err;
            ::getsockopt(pending[i].fd.get(), SOL_SOCKET, SO_ERROR, &err, &len);
            if (err != 0) { last_error = errno_text(err); pending.erase(pending.begin() + static_cast<std::ptrdiff_t>(i)); continue; }
            if (!sock) { address = pending[i].host; sock = std::move(pending[i].fd); }
        }
    }
    pending.clear();   // the losers are closed
    if (!sock && stopping()) return finish("cancelled");
    if (!sock && steady::now() >= deadline) last_error = "timed out";
    if (!sock) return finish(std::format("can't connect to {}: {}", ep_.host, last_error));
    const int one = 1;
    ::setsockopt(sock.get(), IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    // keepalive: a link that died quietly (a laptop sleeping, a NAT that forgot
    // us) is found in about a minute and a half, not hours
    ::setsockopt(sock.get(), SOL_SOCKET, SO_KEEPALIVE, &one, sizeof one);
    {
        const int idle = 60, intvl = 10, cnt = 3;
#ifdef TCP_KEEPALIVE
        ::setsockopt(sock.get(), IPPROTO_TCP, TCP_KEEPALIVE, &idle, sizeof idle);
#elif defined(TCP_KEEPIDLE)
        ::setsockopt(sock.get(), IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof idle);
#endif
#ifdef TCP_KEEPINTVL
        ::setsockopt(sock.get(), IPPROTO_TCP, TCP_KEEPINTVL, &intvl, sizeof intvl);
#endif
#ifdef TCP_KEEPCNT
        ::setsockopt(sock.get(), IPPROTO_TCP, TCP_KEEPCNT, &cnt, sizeof cnt);
#endif
        (void)idle; (void)intvl; (void)cnt;
    }

    Stream st{std::move(sock)};
    std::string err;
#if IRCPP_TLS
    if (ep_.tls) {
        if (auto e = st.start_tls(ep_.host, ep_.verify)) return finish(*e);
        const auto deadline = steady::now() + std::chrono::seconds{15};
        for (;;) {
            const Io r = st.handshake(err);
            if (r == Io::ok) break;
            if (r == Io::failed || r == Io::closed) return finish(err.empty() ? "TLS handshake failed" : err);
            const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - steady::now()).count();
            if (left <= 0 || stopping()) return finish(stopping() ? "cancelled" : "TLS handshake timed out");
            (void)wait_for(st.fd(), r == Io::would_read ? POLLIN : POLLOUT, static_cast<int>(left));
        }
    }
#endif
    emit(ev::Opened{address});

    // ── the line loop ──────────────────────────────────────────────────
    constexpr double burst = 8.0, per_second = 1.0;
    double tokens = burst;
    auto refilled = steady::now();
    std::string inbuf, outbuf;
    std::size_t last_depth = 0;
    char buf[16384];
    bool want_read_for_write = false;   // TLS renegotiation: a write that needs a read

    for (;;) {
        // refill the flood bucket, then move every line it allows out of the queue
        const auto now = steady::now();
        tokens = std::min(burst, tokens + std::chrono::duration<double>(now - refilled).count() * per_second);
        refilled = now;
        bool closing = false;
        std::size_t depth = 0;
        {
            std::lock_guard lk{im.mu};
            while (!im.queue.empty() && tokens >= 1.0 && outbuf.size() < 16384) {
                outbuf += std::move(im.queue.front());
                outbuf += "\r\n";
                im.queue.pop_front();
                tokens -= 1.0;
            }
            closing = im.closing;
            depth = im.queue.size();
        }
        if (depth != last_depth) { emit(ev::Queued{depth}); last_depth = depth; }

        // write what we can
        while (!outbuf.empty()) {
            std::size_t put = 0;
            const Io r = st.write(outbuf.data(), outbuf.size(), put, err);
            if (r == Io::ok) { outbuf.erase(0, put); continue; }
            if (r == Io::failed || r == Io::closed) return finish(err.empty() ? "connection closed" : err);
            want_read_for_write = r == Io::would_read;
            break;
        }
        if (closing && outbuf.empty() && depth == 0) return finish("closed");

        // read what's there
        bool eof = false;
        for (;;) {
            std::size_t got = 0;
            const Io r = st.read(buf, sizeof buf, got, err);
            if (r == Io::ok) { inbuf.append(buf, got); continue; }
            if (r == Io::closed) { eof = true; break; }
            if (r == Io::failed) return finish(err);
            break;
        }
        for (std::size_t nl = inbuf.find('\n'); nl != std::string::npos; nl = inbuf.find('\n')) {
            std::string line = inbuf.substr(0, nl);
            inbuf.erase(0, nl + 1);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty()) emit(ev::Line{std::move(line)});
        }
        if (eof) return finish("the server closed the connection");
        if (st.buffered()) continue;

        // sleep until the socket, a wake-up, or the next flood token (not at
        // all while lines are waiting and the bucket has room for them)
        short events = POLLIN;
        if (!outbuf.empty() && !want_read_for_write) events |= POLLOUT;
        int timeout = closing ? 3000 : -1;
        if (depth > 0 && outbuf.size() < 16384) timeout = tokens >= 1.0 ? 0 : static_cast<int>((1.0 - tokens) / per_second * 1000.0) + 1;
        pollfd p[2] = {{st.fd(), events, 0}, {im.wake_r.get(), POLLIN, 0}};
        const int r = ::poll(p, 2, timeout);
        if (p[1].revents & POLLIN) im.drain_wake();
        if (r == 0 && closing) return finish("closed");
        if (p[0].revents & (POLLERR | POLLNVAL)) return finish("connection error");
    }
}

}  // namespace ircpp::net
