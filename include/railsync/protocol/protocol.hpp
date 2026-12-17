#pragma once
#include "railsync/network/socket.hpp"
namespace rs {
Json parse_request(const std::string&);
Json failure(const std::string& id, const Error&);
Json call(int fd, const std::string& id, const std::string& op, const Json& payload,
          const std::string& session = "", int timeout = 30000);
} // namespace rs
