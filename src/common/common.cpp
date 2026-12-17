#include "railsync/common/common.hpp"
#include <algorithm>
#include <iostream>
#include <syncstream>

namespace rs {
void require(bool ok, const std::string& message) {
    if (!ok)
        throw Error("INVALID", message);
}
std::string field(const Json& p, const std::string& key, size_t max) {
    auto i = p.find(key);
    require(i != p.end() && i->is_string(), "Expected text for " + key);
    auto s = i->get<std::string>();
    require(!s.empty() && s.size() <= max && s.find_first_not_of(' ') != std::string::npos &&
                std::ranges::none_of(s, [](unsigned char c) { return c < 32 || c == 127; }),
            "Invalid " + key);
    return s;
}
std::string code(const Json& p, const std::string& key) {
    auto s = field(p, key, 32);
    require(
        s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") ==
            std::string::npos,
        "Invalid " + key);
    return s;
}
Id integer(const Json& p, const std::string& key, Id low, Id high) {
    auto i = p.find(key);
    require(i != p.end() && i->is_number_integer() && *i >= low && *i <= high,
            "Out of range " + key);
    auto n = i->get<Id>();
    require(n >= low && n <= high, "Invalid " + key);
    return n;
}
std::string date(const Json& p) {
    auto d = field(p, "date", 10);
    require(d.size() == 10 && d[4] == '-' && d[7] == '-' && std::ranges::count(d, '-') == 2 &&
                d.find_first_not_of("0123456789-") == std::string::npos,
            "Use YYYY-MM-DD");
    using namespace std::chrono;
    auto y = std::stoi(d.substr(0, 4));
    auto m = static_cast<unsigned>(std::stoi(d.substr(5, 2)));
    auto day_number = static_cast<unsigned>(std::stoi(d.substr(8)));
    require(y >= 1 && year_month_day{year{y}, month{m}, day{day_number}}.ok(), "Invalid date");
    return d;
}
const Json& items(const Json& p, const char* key, size_t low, size_t high) {
    auto i = p.find(key);
    require(i != p.end() && i->is_array() && i->size() >= low && i->size() <= high,
            "Invalid array " + std::string(key));
    return *i;
}
void log(Level severity, std::string_view message) {
    std::osyncstream(std::cerr) << (severity == Level::INFO ? "INFO " : "ERROR ") << message
                                << '\n';
}
} // namespace rs
