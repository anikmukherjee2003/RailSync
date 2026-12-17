#include "railsync/services/catalog.hpp"
#include <map>
#include <set>
namespace rs {
namespace {
void set_route(Database& db, const Json& p, const std::string& train) {
    const auto& stops = items(p, "stops", 2, 512);
    require(!db.query("SELECT 1 FROM journeys WHERE train=?", train).next(),
            "Route already in service");
    db.query("DELETE FROM stops WHERE train=?", train).run();
    Id index = 0, previous = -1;
    std::set<std::string> seen;
    for (const auto& stop : stops) {
        auto station = code(stop, "station");
        require(seen.insert(station).second, "Repeated station");
        auto arrival = integer(stop, "arrival", 0, 43200),
             departure = integer(stop, "departure", arrival, 43200);
        require(arrival > previous, "Schedule must advance between stops");
        db.query("INSERT INTO stops VALUES(?,?,?,?,?)", train, index++, station, arrival, departure)
            .run();
        previous = departure;
    }
}
Id create_journey(Database& db, const Json& p, const std::string& train) {
    require(db.query("SELECT 1 FROM stops WHERE train=? AND idx=1", train).next(),
            "Configure route first");
    db.query("INSERT INTO journeys(train,date) VALUES(?,?)", train, date(p)).run();
    auto journey = db.inserted();
    std::map<std::string, Id> fares;
    for (const auto& coach : items(p, "coaches", 1, 32)) {
        auto label = code(coach, "coach"), category = code(coach, "class");
        Id capacity = integer(coach, "capacity", 1, 200),
           price = integer(coach, "fare_paise", 1, 10000000);
        auto [entry, added] = fares.emplace(category, price);
        require(added || entry->second == price, "Use one fare per class");
        db.query("INSERT INTO coaches VALUES(?,?,?,?)", journey, label, category, price).run();
        auto seat =
            db.query("INSERT INTO seats(journey,coach,number) VALUES(?,?,?)", journey, label, 1);
        for (Id i = 1; i <= capacity; ++i) {
            seat.reset();
            seat.parameters(journey, label, i);
            seat.run();
        }
    }
    return journey;
}
} // namespace
Json manage(Database& db, const std::string& op, const Json& p) {
    Transaction tx(db);
    Json result = Json::object();
    if (op == "add_station")
        db.query("INSERT INTO stations VALUES(?,?)", code(p, "station"), field(p, "name")).run();
    else {
        auto train = code(p, "train");
        if (op == "add_train")
            db.query("INSERT INTO trains VALUES(?,?)", train, field(p, "name")).run();
        else if (op == "update_train") {
            db.query("UPDATE trains SET name=? WHERE code=?", field(p, "name"), train).run();
            require(db.changed() == 1, "Unknown train");
        } else if (op == "set_route")
            set_route(db, p, train);
        else if (op == "create_journey")
            result["journey_id"] = create_journey(db, p, train);
        else
            throw Error("INVALID", "Unknown operation");
    }
    tx.commit();
    return result;
}
Json route(Database& db, const Json& p) {
    auto q = db.query(R"(SELECT s.idx,s.station,a.name,s.arrival,s.departure FROM stops s
 JOIN stations a ON a.code=s.station WHERE s.train=? ORDER BY s.idx)",
                      code(p, "train"));
    Json out = Json::array();
    while (q.next())
        out.push_back({{"index", q.number()},
                       {"station", q.text(1)},
                       {"name", q.text(2)},
                       {"arrival", q.number(3)},
                       {"departure", q.number(4)}});
    require(!out.empty(), "No route found");
    return out;
}
Json search(Database& db, const Json& p) {
    auto source = code(p, "source"), destination = code(p, "destination");
    require(source != destination, "Choose different stops");
    auto filter = p.contains("class") ? code(p, "class") : "";
    auto offset = p.contains("offset") ? integer(p, "offset", 0) : 0;
    Transaction tx(db, false);
    auto q =
        db.query(R"(SELECT DISTINCT j.id,t.code,t.name,a.idx,z.idx,a.departure,z.arrival,c.class
 FROM journeys j JOIN trains t ON j.train=t.code JOIN stops a ON a.train=t.code
 JOIN stops z ON z.train=t.code JOIN coaches c ON c.journey=j.id
 WHERE j.date=? AND a.station=? AND z.station=? AND a.idx<z.idx AND (?='' OR c.class=?)
 ORDER BY a.departure,j.id,c.class LIMIT 100 OFFSET ?)",
                 date(p), source, destination, filter, filter, offset);
    Json out = Json::array();
    while (q.next()) {
        auto row = availability(db, {q.number(), q.text(7), q.number(3), q.number(4)});
        row.update({{"train", q.text(1)},
                    {"name", q.text(2)},
                    {"departure", q.number(5)},
                    {"arrival", q.number(6)}});
        out.push_back(std::move(row));
    }
    tx.commit();
    return out;
}
} // namespace rs
