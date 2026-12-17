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
    std::mutex mutex;
    std::set<int> sockets;
    bool closing = false;

    // Count queued and running sockets together. Workers release the pool
    // mutex before touching this registry, so there is no reverse lock order.
    bool admit(const std::shared_ptr<Socket>& peer, Pool& pool, const Config& c) {
        std::lock_guard lock(mutex);
        if (closing || sockets.size() >= static_cast<size_t>(c.connections))
            return false;
        sockets.insert(peer->get());
        if (pool.submit(std::packaged_task<void()>([this, peer, &c] {
                process(peer->get(), c);
                std::lock_guard guard(mutex);
                sockets.erase(peer->get());
            })))
            return true;
        sockets.erase(peer->get());
        return false;
    }

    void stop() {
        std::lock_guard lock(mutex);
        closing = true;
        for (int fd : sockets)
            shutdown(fd, SHUT_RD);
    }
    void process(int fd, const Config& c) {
        {
            std::lock_guard lock(mutex);
            if (closing)
                return;
        }
        try {
            thread_local Database db(c.path, c.busy_ms);
            Dispatcher dispatcher{db, c.ttl};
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
            if (e.code == "DATABASE")
                log(Level::ERROR, e.what());
        } catch (...) {
            log(Level::ERROR, "Connection handler failed");
        }
    }
};
} // namespace
Config::Config(const Json& j)
    : host(field(j, "bind")), path(field(j, "database", 4096)), port(setting(j, "port", 0, 65535)),
      workers(setting(j, "workers", 1, 256)), queue(setting(j, "queue", 1, 8192)),
      connections(setting(j, "max_connections", 1, 10000)),
      read_ms(setting(j, "read_ms", 1, 600000)), write_ms(setting(j, "write_ms", 1, 600000)),
      busy_ms(setting(j, "busy_ms", 0, 600000)), ttl(setting(j, "session_seconds", 1, 2592000)) {}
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
        if (!connections.admit(socket, pool, c)) {
            try {
                send_frame(socket->get(),
                           failure("", Error("OVERLOADED", "Connection limit reached")).dump(), 50);
            } catch (const Error&) {
            }
        }
    }
    log(Level::INFO, "Stopping server");
    pool.close();
    connections.stop();
}
} // namespace rs
