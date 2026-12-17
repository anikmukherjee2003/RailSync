#include "../fixture.hpp"
#include <barrier>
#include <future>
namespace rs {
namespace {
template <class F> std::vector<Json> race(const std::string& path, int count, F task) {
    std::barrier gate(count);
    std::vector<std::future<Json>> futures;
    for (int i = 0; i < count; ++i) {
        futures.push_back(std::async(std::launch::async, [&, i] {
            gate.arrive_and_wait();
            Database local(path, 30000);
            return task(local, i);
        }));
    }
    std::vector<Json> out;
    for (auto& result : futures)
        out.push_back(result.get());
    return out;
}
} // namespace
TEST_F(Store, HundredForLastSeat) {
    auto results = race(path, 100, [](Database& d, int i) {
        auto p = trip();
        p["passengers"][0]["name"] = "Passenger " + std::to_string(i);
        return book(d, 1, p);
    });
    EXPECT_EQ(
        std::ranges::count_if(results, [](const auto& r) { return r.at("status") == "CONFIRMED"; }),
        1);
    EXPECT_EQ(scalar("SELECT count(*) FROM bookings WHERE status='WAITLISTED'"), 99);
    EXPECT_EQ(scalar("SELECT count(*) FROM allocations"), 4);
}
TEST_F(Store, AdjacentSegmentsShareSeat) {
    auto results = race(path, 2, [](Database& d, int i) {
        return book(d, 1, i ? trip("DGR", "DHN") : trip("HWH", "DGR"));
    });
    EXPECT_EQ(results[0]["status"], "CONFIRMED");
    EXPECT_EQ(results[1]["status"], "CONFIRMED");
    EXPECT_EQ(results[0]["passengers"], results[1]["passengers"]);
}
TEST_F(Store, OverlapAndDatabaseGuard) {
    auto results = race(path, 2, [](Database& d, int i) {
        return book(d, 1, i ? trip("BWN", "DHN") : trip("HWH", "ASN"));
    });
    EXPECT_NE(results[0]["status"], results[1]["status"]);
    // Deliberately bypass the allocator and try to steal occupied segment 1.
    Transaction tx(db);
    db.execute("UPDATE bookings SET status='CONFIRMED' WHERE id=2");
    EXPECT_THROW(
        db.execute(
            "INSERT INTO allocations SELECT journey,seat,1,2,2 FROM allocations WHERE segment=1"),
        Error);
}
TEST_F(Store, ConcurrentPromotion) {
    std::vector<Json> owners, waiting;
    for (int i = 0; i < 4; ++i)
        owners.push_back(book(db, 1, trip("HWH", "DHN", 1, "SL")));
    for (int i = 0; i < 8; ++i)
        waiting.push_back(book(db, 1, trip("HWH", "DHN", 1, "SL")));
    race(path, 4,
         [&](Database& d, int i) { return cancel(d, 1, owners.at(static_cast<size_t>(i))); });
    for (size_t i = 0; i < waiting.size(); ++i)
        EXPECT_EQ(status(db, 1, waiting[i])["status"], i < 4 ? "CONFIRMED" : "WAITLISTED");
    EXPECT_EQ(scalar("SELECT count(*) FROM allocations"), 16);
}
TEST_F(Store, CompetingCancellations) {
    auto first = book(db, 1, trip());
    auto second = book(db, 1, trip());
    auto results = race(path, 12, [&](Database& d, int) {
        try {
            return cancel(d, 1, first);
        } catch (const Error& e) {
            if (e.code != "CONFLICT")
                throw;
            return Json(nullptr);
        }
    });
    EXPECT_EQ(std::ranges::count(results, Json(nullptr)), 11);
    EXPECT_EQ(status(db, 1, second)["status"], "CONFIRMED");
}
TEST_F(Store, Churn) {
    race(path, 16, [](Database& d, int i) {
        for (int n = 0; n < 10; ++n) {
            auto request = (i + n) % 2 ? trip("HWH", "DGR", 2, "SL") : trip("BWN", "DHN", 1, "SL");
            auto r = book(d, 1, request);
            cancel(d, 1, r);
        }
        return Json(true);
    });
    EXPECT_EQ(scalar("SELECT count(*) FROM bookings WHERE status='CANCELLED'"), 160);
    EXPECT_EQ(scalar("SELECT count(*) FROM allocations"), 0);
}
} // namespace rs
