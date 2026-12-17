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
    if (op == "logout") {
        logout(db, token);
        return Json::object();
    }
    auto user = authenticate(db, token);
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
    if (op == "book_ticket")
        return book(db, user.id, p);
    if (op == "cancel")
        return cancel(db, user.id, p);
    if (op == "pnr")
        return status(db, user.id, p);
    if (op == "history")
        return history(db, user.id, p);
    if (op == "add_station" || op == "add_train" || op == "create_journey") {
        if (!user.admin)
            throw Error("FORBIDDEN", "Administrator required");
        return manage(db, op, p);
    }
    throw Error("INVALID", "Unknown operation");
}

Json Dispatcher::handle(const std::string& wire) {
    std::string id;
    try {
        auto r = parse_request(wire);
        id = code(r, "request_id");
        auto op = code(r, "operation");
        integer(r, "version", 1, 1);
        require(r.contains("payload") && r.at("payload").is_object(), "Expected payload object");
        auto token = r.value("session", std::string{});
        require(token.size() <= 64, "Invalid session");
        auto result = dispatch(op, r.at("payload"), token);
        return {{"request_id", id}, {"success", true}, {"data", std::move(result)}};
    } catch (const Error& e) {
        if (e.code == "DATABASE" || e.code == "SECURITY")
            log(Level::ERROR, e.what());
        return failure(id, e);
    } catch (const Json::exception&) {
        return failure(id, Error("INVALID", "Invalid JSON field"));
    } catch (...) {
        log(Level::ERROR, "Unexpected request failure");
        return failure(id, Error("INTERNAL", "Request failed"));
    }
}
} // namespace rs
