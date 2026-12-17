#include "railsync/services/dispatcher.hpp"
#include "railsync/security/auth.hpp"
#include "railsync/services/catalog.hpp"
namespace rs {
Json Dispatcher::dispatch(const std::string& op, const Json& p, const std::string& token) {
    if (op == "register") {
        register_user(db, p);
        return {{"role", "PASSENGER"}};
    }
    if (op == "login")
        return login(db, p, ttl);
    auto user = authenticate(db, token);
    if (op == "logout") {
        logout(db, token);
        return Json::object();
    }
    if (op == "search")
        return search(db, p);
    if (op == "route")
        return route(db, p);
    if (op == "availability") {
        Transaction tx(db, false);
        auto out = availability(db, resolve(db, p));
        tx.commit();
        return out;
    }
    if (op == "book_ticket") {
        auto result = book(db, user.id, p);
        if (result.at("status") == "CONFIRMED")
            ++metrics.confirmed;
        else
            ++metrics.waiting;
        return result;
    }
    if (op == "cancel") {
        auto result = cancel(db, user.id, p);
        ++metrics.cancelled;
        return result;
    }
    if (op == "pnr")
        return status(db, user.id, p);
    if (op == "history")
        return history(db, user.id, p);
    if (!user.admin)
        throw Error("FORBIDDEN", "Administrator required");
    if (op == "metrics")
        return metrics.snapshot();
    return manage(db, op, p);
}
Json Dispatcher::handle(const std::string& wire) {
    auto begin = Clock::now();
    std::string id, op, reason;
    Json response;
    Level severity = Level::INFO;
    try {
        auto r = parse_request(wire);
        id = code(r, "request_id");
        op = code(r, "operation");
        integer(r, "version", 1, 1);
        require(r.contains("payload") && r.at("payload").is_object(), "Expected payload object");
        auto token = r.value("session", std::string{});
        require(token.size() <= 64, "Invalid session");
        auto result = dispatch(op, r.at("payload"), token);
        response = {{"request_id", id}, {"success", true}, {"data", std::move(result)}};
    } catch (const Error& e) {
        reason = e.code;
        if (reason == "BUSY")
            ++metrics.busy;
        severity = reason == "DATABASE" ? Level::ERROR : Level::WARN;
        response = failure(id, e);
    } catch (const Json::exception&) {
        reason = "INVALID";
        severity = Level::WARN;
        response = failure(id, Error(reason, "Invalid JSON field"));
    } catch (...) {
        reason = "INTERNAL";
        severity = Level::ERROR;
        response = failure(id, Error(reason, "Request failed"));
    }
    auto us = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - begin).count();
    metrics.micros.fetch_add(static_cast<uint64_t>(us));
    if (reason.empty())
        ++metrics.success;
    else
        ++metrics.fail;
    if (severity >= threshold)
        log(severity, "id=" + id + " operation=" + op + " us=" + std::to_string(us) +
                          " error=" + (reason.empty() ? "none" : reason));
    return response;
}
} // namespace rs
