#pragma once
#include "railsync/common/common.hpp"
namespace rs {
struct Config {
    std::string host, path;
    int port, workers, queue, connections, read_ms, write_ms, busy_ms, ttl;
    Level threshold;
    explicit Config(const Json&);
};
void serve(const Config&);
} // namespace rs
