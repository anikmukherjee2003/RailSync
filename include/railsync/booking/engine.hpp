#pragma once
#include "railsync/storage/database.hpp"
namespace rs {
struct Trip {
    Id journey;
    std::string category;
    Id first, last;
};
Trip resolve(Database&, const Json&);
Json availability(Database&, const Trip&);
Json book(Database&, Id user, const Json&);
Json cancel(Database&, Id user, const Json&);
Json status(Database&, Id user, const Json&);
Json history(Database&, Id user, const Json&);
} // namespace rs
