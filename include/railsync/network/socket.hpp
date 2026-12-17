#pragma once
#include "railsync/common/common.hpp"
#include <optional>
namespace rs {
class Socket {
    int fd;

  public:
    explicit Socket(int descriptor) : fd(descriptor) {}
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;
    Socket(Socket&&) noexcept;
    Socket& operator=(Socket&&) noexcept;
    ~Socket();
    int get() const {
        return fd;
    }
    static Socket listen_on(const std::string&, int port, int backlog);
    static Socket connect_to(const std::string&, int port, int timeout_ms = 5000);
    std::optional<Socket> accept_one() const;
    int port() const;
};
constexpr size_t max_frame = 262144;
std::optional<std::string> receive_frame(int fd, int timeout_ms);
void send_frame(int fd, const std::string&, int timeout_ms);
} // namespace rs
