#include "railsync/booking/engine.hpp"
#include "railsync/security/auth.hpp"
#include <map>
namespace rs {
namespace {
// The primary key supports one bounded range probe per candidate seat.
constexpr auto free_sql = R"(
 SELECT s.id FROM seats s JOIN coaches c ON c.journey=s.journey AND c.code=s.coach
 WHERE s.journey=? AND c.class=? AND NOT EXISTS(
 SELECT 1 FROM allocations a WHERE a.journey=s.journey AND a.seat=s.id
 AND a.segment>=? AND a.segment<?)
 ORDER BY s.coach,s.number LIMIT ?)";
std::vector<Id> free_seats(Database& db, const Trip& t, Id limit) {
    auto q = db.query(free_sql, t.journey, t.category, t.first, t.last, limit);
    std::vector<Id> seats;
    while (q.next())
        seats.push_back(q.number());
    return seats;
}
std::pair<Id, Id> inventory(Database& db, const Trip& t) {
    auto q = db.query(R"(SELECT count(*),min(fare) FROM coaches c JOIN seats s
 ON s.journey=c.journey AND s.coach=c.code WHERE c.journey=? AND c.class=?)",
                      t.journey, t.category);
    q.next();
    require(q.number() > 0, "Unknown class for journey");
    return {q.number(), q.number(1)};
}
// Caller holds the SQLite writer reservation. Never write a partial group.
bool confirm(Database& db, Id booking, const Trip& t, const std::vector<Id>& people) {
    auto seats = free_seats(db, t, static_cast<Id>(people.size()));
    if (seats.size() != people.size())
        return false;
    db.query("UPDATE bookings SET status='CONFIRMED' WHERE id=? AND status='WAITLISTED'", booking)
        .run();
    if (db.changed() != 1)
        throw Error("CONFLICT", "Booking state changed");
    auto insert = db.prepare("INSERT INTO allocations VALUES(?,?,?,?,?)");
    for (size_t i = 0; i < people.size(); ++i) {
        for (Id segment = t.first; segment < t.last; ++segment) {
            insert.reset();
            insert.parameters(t.journey, seats[i], segment, booking, people[i]);
            insert.run();
        }
    }
    return true;
}
void promote(Database& db, Id journey, const std::string& category, Id start, Id end) {
    // Materialize ids before mutating the partial index being scanned.
    auto q = db.query(R"(SELECT id,first,last,
 (SELECT count(*) FROM passengers WHERE booking=bookings.id)
 FROM bookings WHERE journey=? AND class=?
 AND status='WAITLISTED' AND first<? AND last>? ORDER BY id)",
                      journey, category, end, start);
    struct Candidate {
        Id id, first, last, size;
    };
    std::vector<Candidate> candidates;
    while (q.next())
        candidates.push_back({q.number(), q.number(1), q.number(2), q.number(3)});
    // This writer only consumes seats during promotion. A failed fit stays
    // impossible for the same interval and any equally large or larger party.
    std::map<std::pair<Id, Id>, Id> failed;
    for (auto c : candidates) {
        auto interval = std::pair{c.first, c.last};
        auto bound = failed.find(interval);
        if (bound != failed.end() && c.size >= bound->second)
            continue;
        auto party = db.query("SELECT id FROM passengers WHERE booking=? ORDER BY id", c.id);
        std::vector<Id> ids;
        while (party.next())
            ids.push_back(party.number());
        if (!confirm(db, c.id, {journey, category, c.first, c.last}, ids))
            failed[interval] = c.size;
    }
}
Json details(Database& db, Id user, const std::string& pnr) {
    auto q = db.query(R"(SELECT b.id,b.status,b.journey,b.class,a.station,z.station,j.date,j.train,
 b.first,b.last,b.created FROM bookings b JOIN journeys j ON j.id=b.journey
 JOIN stops a ON a.train=j.train AND a.idx=b.first
 JOIN stops z ON z.train=j.train AND z.idx=b.last WHERE b.user_id=? AND b.pnr=?)",
                      user, pnr);
    if (!q.next())
        throw Error("NOT_FOUND", "No such booking");
    Json result = {{"pnr", pnr},         {"status", q.text(1)}, {"journey_id", q.number(2)},
                   {"class", q.text(3)}, {"source", q.text(4)}, {"destination", q.text(5)},
                   {"date", q.text(6)},  {"train", q.text(7)},  {"created", q.number(10)}};
    Trip t{q.number(2), q.text(3), q.number(8), q.number(9)};
    auto rows = db.query(R"(SELECT p.name,s.coach,s.number FROM passengers p
 LEFT JOIN allocations a ON a.passenger=p.id AND a.segment=?
 LEFT JOIN seats s ON s.id=a.seat WHERE p.booking=? ORDER BY p.id)",
                         t.first, q.number());
    auto list = Json::array();
    while (rows.next()) {
        Json person = {{"name", rows.text()}};
        if (rows.number(2) > 0) {
            person["coach"] = rows.text(1);
            person["seat"] = rows.number(2);
        }
        list.push_back(std::move(person));
    }
    auto [capacity, fare] = inventory(db, t);
    result["total_paise"] = fare * (t.last - t.first) * static_cast<Id>(list.size());
    result["passengers"] = std::move(list);
    if (q.text(1) == "WAITLISTED") {
        auto position = db.query("SELECT count(*) FROM bookings WHERE journey=? AND class=? AND "
                                 "status='WAITLISTED' AND id<=?",
                                 t.journey, t.category, q.number());
        position.next();
        result["position"] = position.number();
    }
    return result;
}
} // namespace
Trip resolve(Database& db, const Json& p) {
    auto id = integer(p, "journey_id");
    auto q = db.query(R"(SELECT a.idx,z.idx FROM journeys j
 JOIN stops a ON j.train=a.train JOIN stops z ON j.train=z.train
 WHERE j.id=? AND a.station=? AND z.station=? AND a.idx<z.idx)",
                      id, code(p, "source"), code(p, "destination"));
    require(q.next(), "Unknown journey or invalid stop order");
    return {id, code(p, "class"), q.number(), q.number(1)};
}
Json availability(Database& db, const Trip& t) {
    auto [capacity, fare] = inventory(db, t);
    return {{"journey_id", t.journey},
            {"class", t.category},
            {"available", free_seats(db, t, -1).size()},
            {"capacity", capacity},
            {"fare_paise", fare * (t.last - t.first)}};
}
Json book(Database& db, Id user, const Json& p) {
    std::vector<std::string> names;
    for (const auto& person : items(p, "passengers", 1, 12))
        names.push_back(field(person, "name"));
    // Acquire the SQLite writer slot before reading inventory or picking seats.
    Transaction tx(db);
    auto trip = resolve(db, p);
    require(static_cast<Id>(names.size()) <= inventory(db, trip).first,
            "Party exceeds total class capacity");
    auto pnr = "RS" + random_id(12);
    db.query(R"(INSERT INTO bookings(pnr,user_id,journey,class,first,last,status)
 VALUES(?,?,?,?,?,?,'WAITLISTED'))",
             pnr, user, trip.journey, trip.category, trip.first, trip.last)
        .run();
    auto booking = db.inserted();
    std::vector<Id> ids;
    for (const auto& name : names) {
        db.query("INSERT INTO passengers(booking,name) VALUES(?,?)", booking, name).run();
        ids.push_back(db.inserted());
    }
    confirm(db, booking, trip, ids);
    auto result = details(db, user, pnr);
    tx.commit();
    return result;
}
Json cancel(Database& db, Id user, const Json& p) {
    auto pnr = code(p, "pnr");
    Transaction tx(db);
    auto q = db.query(
        "SELECT id,status,journey,class,first,last FROM bookings WHERE pnr=? AND user_id=?", pnr,
        user);
    if (!q.next())
        throw Error("NOT_FOUND", "No such booking");
    auto old = q.text(1);
    if (old == "CANCELLED")
        throw Error("CONFLICT", "Already cancelled");
    auto id = q.number();
    Trip t{q.number(2), q.text(3), q.number(4), q.number(5)};
    q.reset();
    db.query("DELETE FROM allocations WHERE booking=?", id).run();
    db.query("UPDATE bookings SET status='CANCELLED' WHERE id=?", id).run();
    // Promotion sees the released legs before any other writer can claim them.
    if (old == "CONFIRMED")
        promote(db, t.journey, t.category, t.first, t.last);
    tx.commit();
    return {{"pnr", pnr}, {"status", "CANCELLED"}};
}
Json status(Database& db, Id user, const Json& p) {
    Transaction tx(db, false);
    auto result = details(db, user, code(p, "pnr"));
    tx.commit();
    return result;
}
Json history(Database& db, Id user, const Json& p) {
    auto q = db.query(R"(SELECT id,pnr,status,journey,class,created FROM bookings
 WHERE user_id=? AND id<? ORDER BY id DESC LIMIT 50)",
                      user, p.contains("before") ? integer(p, "before") : INT64_MAX);
    auto records = Json::array();
    while (q.next())
        records.push_back({{"id", q.number()},
                           {"pnr", q.text(1)},
                           {"status", q.text(2)},
                           {"journey_id", q.number(3)},
                           {"class", q.text(4)},
                           {"created", q.number(5)}});
    return records;
}
} // namespace rs
