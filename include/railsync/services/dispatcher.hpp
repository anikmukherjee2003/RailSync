#pragma once
#include "railsync/protocol/protocol.hpp"
#include "railsync/storage/database.hpp"
namespace rs {
struct Dispatcher {
    Database& db;
    Metrics& metrics;
    int ttl;
    Level threshold;
    Json handle(const std::string&);

  private:
    Json dispatch(const std::string&, const Json&, const std::string&);
};
} // namespace rs
