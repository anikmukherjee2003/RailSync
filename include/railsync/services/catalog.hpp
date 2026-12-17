#pragma once
#include "railsync/booking/engine.hpp"
namespace rs {
Json manage(Database&, const std::string& operation, const Json&);
Json search(Database&, const Json&);
Json route(Database&, const Json&);
} // namespace rs
