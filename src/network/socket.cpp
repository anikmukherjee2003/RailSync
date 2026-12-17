#include "railsync/network/socket.hpp"
#include <arpa/inet.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <system_error>
#include <unistd.h>
#include <utility>
namespace rs {
namespace {
[[noreturn]] void fail(const char* action) {
    throw Error("NETWORK", std::string(action) + " " + std::generic_category().message(errno));
}
sockaddr_in address(const std::string& host, int port) {
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    require(port >= 0 && port <= 65535, "Invalid port");
    addr.sin_port = htons(static_cast<uint16_t>(port));
    require(inet_pton(AF_INET, host == "localhost" ? "127.0.0.1" : host.c_str(), &addr.sin_addr) ==
                1,
            "Expected IPv4 address");
    return addr;
}
Socket create() {
    Socket s(socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0));
    if (s.get() < 0)
        fail("socket");
    int yes = 1;
    if (setsockopt(s.get(), IPPROTO_TCP, TCP_NODELAY, &yes, sizeof yes) < 0)
        fail("TCP_NODELAY");
    return s;
}
Clock::time_point deadline(int ms) {
    return Clock::now() + std::chrono::milliseconds(ms);
}
void wait_io(int fd, short events, Clock::time_point end) {
    pollfd p{fd, events, 0};
    while (true) {
        auto left = std::chrono::ceil<std::chrono::milliseconds>(end - Clock::now()).count();
        if (left <= 0)
            throw Error("TIMEOUT", "Socket deadline exceeded");
        int n = poll(&p, 1, static_cast<int>(left));
        if (n > 0)
            return;
        if (n < 0 && errno != EINTR)
            fail("poll");
    }
}
// Clean EOF is only valid before a new header.
bool read_exact(int fd, char* dst, size_t size, Clock::time_point end, bool header) {
    size_t done = 0;
    while (done < size) {
        wait_io(fd, POLLIN, end);
        auto n = recv(fd, dst + done, size - done, 0);
        if (n == 0) {
            if (!done && header)
                return false;
            throw Error("TRUNCATED", "Incomplete frame");
        }
        if (n < 0) {
            if (errno == EAGAIN || errno == EINTR || errno == EWOULDBLOCK)
                continue;
            fail("recv");
        }
        done += static_cast<size_t>(n);
    }
    return true;
}
} // namespace
Socket::Socket(Socket&& other) noexcept : fd(std::exchange(other.fd, -1)) {}
Socket& Socket::operator=(Socket&& other) noexcept {
    if (this != &other) {
        if (fd >= 0)
            ::close(fd);
        fd = std::exchange(other.fd, -1);
    }
    return *this;
}
Socket::~Socket() {
    if (fd >= 0)
        ::close(fd);
}
Socket Socket::listen_on(const std::string& host, int port, int backlog) {
    auto a = address(host, port);
    auto s = create();
    int yes = 1;
    if (setsockopt(s.fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes) < 0)
        fail("SO_REUSEADDR");
    if (bind(s.fd, reinterpret_cast<sockaddr*>(&a), sizeof a) < 0)
        fail("bind");
    if (listen(s.fd, backlog) < 0)
        fail("listen");
    return s;
}
Socket Socket::connect_to(const std::string& host, int port, int ms) {
    auto a = address(host, port);
    auto s = create();
    if (connect(s.fd, reinterpret_cast<sockaddr*>(&a), sizeof a) < 0) {
        if (errno != EINPROGRESS && errno != EINTR)
            fail("connect");
        wait_io(s.fd, POLLOUT, deadline(ms));
        int result = 0;
        socklen_t len = sizeof result;
        if (getsockopt(s.fd, SOL_SOCKET, SO_ERROR, &result, &len) < 0)
            fail("connect status");
        if (result) {
            errno = result;
            fail("connect");
        }
    }
    return s;
}
std::optional<Socket> Socket::accept_one() const {
    auto peer = accept4(fd, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
    if (peer < 0) {
        if (errno == EINTR || errno == EAGAIN || errno == ECONNABORTED)
            return {};
        fail("accept");
    }
    return Socket(peer);
}
int Socket::port() const {
    sockaddr_in a{};
    socklen_t len = sizeof a;
    if (getsockname(fd, reinterpret_cast<sockaddr*>(&a), &len) < 0)
        fail("getsockname");
    return ntohs(a.sin_port);
}
std::optional<std::string> receive_frame(int fd, int ms) {
    auto end = deadline(ms);
    uint32_t prefix{};
    if (!read_exact(fd, reinterpret_cast<char*>(&prefix), sizeof prefix, end, true))
        return {};
    auto size = ntohl(prefix);
    if (size == 0 || size > max_frame)
        throw Error("SIZE", "Invalid frame length");
    std::string payload(size, ' ');
    read_exact(fd, payload.data(), size, end, false);
    return payload;
}
void send_frame(int fd, const std::string& payload, int ms) {
    if (payload.empty() || payload.size() > max_frame)
        throw Error("SIZE", "Invalid frame length");
    auto prefix = htonl(static_cast<uint32_t>(payload.size()));
    std::string wire(reinterpret_cast<char*>(&prefix), sizeof prefix);
    wire += payload;
    auto end = deadline(ms);
    size_t offset = 0;
    while (offset < wire.size()) {
        wait_io(fd, POLLOUT, end);
        auto n = send(fd, wire.data() + offset, wire.size() - offset, MSG_NOSIGNAL);
        if (n < 0 && (errno == EAGAIN || errno == EINTR || errno == EWOULDBLOCK))
            continue;
        if (n <= 0)
            fail("send");
        offset += static_cast<size_t>(n);
    }
}
} // namespace rs
