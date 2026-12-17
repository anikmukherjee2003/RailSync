#include "railsync/protocol/protocol.hpp"
namespace rs {
Json parse_request(const std::string& wire) {
    // Bound nesting before constructing the DOM, including unknown fields.
    int depth = 0;
    bool quoted = false, escaped = false;
    for (char c : wire) {
        if (escaped) {
            escaped = false;
            continue;
        }
        if (quoted && c == '\\') {
            escaped = true;
            continue;
        }
        if (c == '"')
            quoted = !quoted;
        if (quoted)
            continue;
        if ((c == '[' || c == '{') && ++depth > 24)
            throw Error("INVALID", "Nesting limit");
        if (c == ']' || c == '}')
            --depth;
    }
    auto r = Json::parse(wire, nullptr, false);
    require(r.is_object(), "Expected JSON object");
    return r;
}
Json failure(const std::string& id, const Error& e) {
    return {{"request_id", id},
            {"success", false},
            {"error", {{"code", e.code}, {"message", e.what()}}}};
}
Json call(int fd, const std::string& id, const std::string& op, const Json& payload,
          const std::string& session, int timeout) {
    Json r = {{"version", 1},
              {"request_id", id},
              {"operation", op},
              {"payload", payload},
              {"session", session}};
    send_frame(fd, r.dump(), timeout);
    auto response = receive_frame(fd, timeout);
    if (!response)
        throw Error("NETWORK", "Server closed connection");
    auto out = Json::parse(*response, nullptr, false);
    if (!out.is_object() || !out.contains("success") || !out["success"].is_boolean())
        throw Error("PROTOCOL", "Invalid reply");
    if (out.value("request_id", "") != id &&
        !(out.contains("error") && out["error"].value("code", "") == "OVERLOADED"))
        throw Error("PROTOCOL", "Reply id mismatch");
    return out;
}
} // namespace rs
