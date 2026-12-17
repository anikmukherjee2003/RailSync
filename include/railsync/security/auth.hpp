#pragma once
#include "railsync/storage/database.hpp"
namespace rs {
struct User {
    Id id;
    bool admin;
};
std::string random_id(size_t bytes);
void register_user(Database&, const Json&, bool admin = false);
Json login(Database&, const Json&, int ttl);
User authenticate(Database&, const std::string& token);
void logout(Database&, const std::string& token);
} // namespace rs
