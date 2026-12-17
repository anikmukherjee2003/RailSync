#include "railsync/network/server.hpp"
#include "railsync/concurrency/pool.hpp"
#include "railsync/services/dispatcher.hpp"
#include <csignal>
#include <iostream>
#include <poll.h>
#include <set>
#include <sys/signalfd.h>
#include <sys/socket.h>
namespace rs {
namespace {
int setting(const Json& j, const std::string& key, int low, int high) {
    return static_cast<int>(integer(j, key, low, high));
}
// Protect descriptor lifetimes while interrupting idle reads on shutdown.
struct Connections {
    Metrics metrics;
    std::mutex mutex;
    std::set<int> sockets;
    bool closing = false;
    void stop() {
        std::lock_guard lock(mutex);
        closing = true;
        for (int fd : sockets)
            shutdown(fd, SHUT_RD);
    }
    void process(int fd, const Config& c) {
        {
            std::lock_guard lock(mutex);
            --metrics.queued;
            if (closing)
                return;
            sockets.insert(fd);
            ++metrics.active;
        }
        try {
            thread_local Database db(c.path, c.busy_ms);
            Dispatcher dispatcher{db, metrics, c.ttl, c.threshold};
            while (auto frame = receive_frame(fd, c.read_ms)) {
                auto reply = dispatcher.handle(*frame);
                send_frame(fd, reply.dump(), c.write_ms);
            }
        } catch (const Error& e) {
            if (e.code == "SIZE") {
                try {
                    send_frame(fd, failure("", e).dump(), c.write_ms);
                } catch (const Error&) {
                }
            }
            if (c.threshold == Level::DEBUG || e.code == "DATABASE")
                log(e.code == "DATABASE" ? Level::ERROR : Level::DEBUG, "connection=" + e.code);
        } catch (...) {
            log(Level::ERROR, "Connection handler failed");
        }
        std::lock_guard lock(mutex);
        --metrics.active;
        sockets.erase(fd);
    }
};
} // namespace
Config::Config(const Json& j)
    : host(field(j, "bind")), path(field(j, "database", 4096)), port(setting(j, "port", 0, 65535)),
      workers(setting(j, "workers", 1, 256)), queue(setting(j, "queue", 1, 8192)),
      connections(setting(j, "max_connections", 1, 10000)),
      read_ms(setting(j, "read_ms", 1, 600000)), write_ms(setting(j, "write_ms", 1, 600000)),
      busy_ms(setting(j, "busy_ms", 0, 600000)), ttl(setting(j, "session_seconds", 1, 2592000)),
      threshold(level(field(j, "log_level"))) {}
void serve(const Config& c) {
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);
    if (pthread_sigmask(SIG_BLOCK, &signals, nullptr) != 0)
        throw Error("SIGNAL", "Cannot block signals");
    Socket events(signalfd(-1, &signals, SFD_CLOEXEC));
    if (events.get() < 0)
        throw Error("SIGNAL", "Cannot open signal descriptor");
    auto listener = Socket::listen_on(c.host, c.port, c.queue);
    Connections connections;
    Pool pool(static_cast<size_t>(c.workers), static_cast<size_t>(c.queue));
    std::cout << "READY " << listener.port() << std::endl;
    pollfd watched[] = {{listener.get(), POLLIN, 0}, {events.get(), POLLIN, 0}};
    auto& m = connections.metrics;
    while (true) {
        if (poll(watched, 2, -1) < 0) {
            if (errno == EINTR)
                continue;
            throw Error("NETWORK", "Listener poll failed");
        }
        if (watched[1].revents)
            break;
        auto peer = listener.accept_one();
        if (!peer)
            continue;
        auto socket = std::make_shared<Socket>(std::move(*peer));
        bool accepted = false;
        {
            std::lock_guard lock(connections.mutex);
            if (m.active.load() + m.queued.load() < static_cast<uint64_t>(c.connections)) {
                ++m.queued;
                accepted = pool.submit(std::packaged_task<void()>(
                    [socket, &connections, &c] { connections.process(socket->get(), c); }));
                if (!accepted)
                    --m.queued;
            }
        }
        if (!accepted) {
            try {
                send_frame(socket->get(),
                           failure("", Error("OVERLOADED", "Connection limit reached")).dump(), 50);
            } catch (const Error&) {
            }
        }
    }
    pool.close();
    connections.stop();
}
} // namespace rs
