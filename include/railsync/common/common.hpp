#pragma once
#include <atomic>
#include <chrono>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <string_view>
namespace rs {
using Json = nlohmann::json;
using Id = std::int64_t;
using Clock = std::chrono::steady_clock;
class Error : public std::runtime_error {
  public:
    std::string code;
    Error(std::string c, const std::string& message) : runtime_error(message), code(std::move(c)) {}
};
void require(bool ok, const std::string& message);
std::string field(const Json&, const std::string& key, size_t max = 80);
std::string code(const Json&, const std::string& key);
Id integer(const Json&, const std::string& key, Id low = 1, Id high = 2147483647);
std::string date(const Json&);
const Json& items(const Json&, const char* key, size_t low, size_t high);
enum class Level { DEBUG, INFO, WARN, ERROR };
Level level(std::string_view);
void log(Level, const std::string&);
struct Metrics {
    std::atomic_uint64_t active{}, queued{}, success{}, fail{}, confirmed{}, waiting{}, cancelled{},
        busy{}, micros{};
    Json snapshot() const;
};
} // namespace rs
