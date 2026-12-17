#include "../fixture.hpp"
#include "railsync/concurrency/pool.hpp"
#include "railsync/security/auth.hpp"
#include <sys/socket.h>
#include <thread>
namespace rs {
TEST(Validation, CalendarAndTypes) {
    EXPECT_EQ(date({{"date", "2028-02-29"}}), "2028-02-29");
    EXPECT_THROW(date({{"date", "2030-02-29"}}), Error);
    EXPECT_THROW(date({{"date", "2028-04-31"}}), Error);
    EXPECT_THROW(code({{"train", "X'; DROP"}}, "train"), Error);
    EXPECT_THROW(integer({{"x", 1.5}}, "x"), Error);
    EXPECT_THROW(integer({{"x", UINT64_MAX}}, "x"), Error);
    EXPECT_THROW(field({{"x", "  "}}, "x"), Error);
}
TEST_F(Store, RollbackOnException) {
    EXPECT_THROW(
        {
            Transaction tx(db);
            db.execute("INSERT INTO stations VALUES('NEW','New Town')");
            db.execute("INSERT INTO stations VALUES('HWH','Duplicate')");
        },
        Error);
    EXPECT_EQ(scalar("SELECT count(*) FROM stations WHERE code='NEW'"), 0);
}
TEST_F(Store, RollbackAfterPartialSeatInsert) {
    // Force a failure after the first passenger's entire allocation was written.
    db.execute(R"(CREATE TRIGGER fail_second BEFORE INSERT ON allocations
                  WHEN NEW.passenger=2 BEGIN SELECT RAISE(ABORT,'test'); END)");
    EXPECT_THROW(book(db, 1, trip("HWH", "DHN", 2, "SL")), Error);
    EXPECT_EQ(scalar("SELECT count(*) FROM allocations"), 0);
    EXPECT_EQ(scalar("SELECT count(*) FROM passengers"), 0);
    EXPECT_EQ(scalar("SELECT count(*) FROM bookings"), 0);
}
TEST_F(Store, BusyWriterReturnsStructuredError) {
    Database competing(path, 1);
    Transaction writer(db);
    try {
        book(competing, 1, trip());
        FAIL() << "Second writer unexpectedly succeeded";
    } catch (const Error& error) {
        EXPECT_EQ(error.code, "BUSY");
    }
    EXPECT_EQ(scalar("SELECT count(*) FROM bookings"), 0);
}
TEST_F(Store, FailedFitDoesNotBlockSmallerOrDifferentIntervals) {
    auto reserve = [&](int size, std::string from, std::string to) {
        return book(db, 1, trip(from, to, size, "SL"));
    };
    reserve(3, "HWH", "DHN");
    auto last = reserve(1, "HWH", "DHN");
    auto first = reserve(2, "HWH", "DGR");
    auto second = reserve(3, "HWH", "DGR");
    auto small = reserve(1, "HWH", "DGR");
    auto other = reserve(1, "DGR", "DHN");
    cancel(db, 1, last);
    EXPECT_EQ(status(db, 1, first)["position"], 1);
    EXPECT_EQ(status(db, 1, second)["position"], 2);
    EXPECT_EQ(status(db, 1, small)["status"], "CONFIRMED");
    EXPECT_EQ(status(db, 1, other)["status"], "CONFIRMED");
}
TEST_F(Store, InvalidRouteAndTrain) {
    Json p = {{"train", "NEW"},
              {"name", "Test"},
              {"stops", Json::array({{{"station", "HWH"}, {"arrival", 0}, {"departure", 1}},
                                     {{"station", "BWN"}, {"arrival", 1}, {"departure", 5}}})}};
    EXPECT_THROW(manage(db, "add_train", p), Error);
    p["stops"][1]["arrival"] = 2;
    p["stops"][1]["station"] = "HWH";
    EXPECT_THROW(manage(db, "add_train", p), Error);
    EXPECT_EQ(scalar("SELECT count(*) FROM trains WHERE code='NEW'"), 0);
    p["stops"][1]["station"] = "BWN";
    manage(db, "add_train", p);
    EXPECT_EQ(route(db, p).size(), 2U);
    p["train"] = "RS101";
    EXPECT_THROW(manage(db, "add_train", p), Error);
    EXPECT_EQ(route(db, p).size(), 5U);
    EXPECT_THROW(resolve(db, trip("ASN", "ASN")), Error);
    EXPECT_THROW(resolve(db, trip("DHN", "HWH")), Error);
    EXPECT_THROW(resolve(db, trip("HWH", "GAYA")), Error);
}
TEST_F(Store, LongRouteAcrossWordBoundaries) {
    Json p = {{"train", "LONG"}, {"name", "Long Line"}, {"stops", Json::array()}};
    for (int i = 0; i <= 130; ++i) {
        auto station = "L" + std::to_string(i);
        manage(db, "add_station", {{"station", station}, {"name", station}});
        p["stops"].push_back(
            {{"station", station}, {"arrival", i * 10}, {"departure", i * 10 + 1}});
    }
    manage(db, "add_train", p);
    p["date"] = "2030-03-01";
    p["coaches"] =
        Json::array({{{"coach", "C"}, {"class", "CC"}, {"capacity", 1}, {"fare_paise", 7}}});
    auto j = manage(db, "create_journey", p);
    auto segment = [&](int first, int last) {
        auto t = trip("L" + std::to_string(first), "L" + std::to_string(last));
        t.update(j);
        return book(db, 1, t);
    };
    auto a = segment(0, 64), b = segment(64, 130);
    EXPECT_EQ(a["status"], "CONFIRMED");
    EXPECT_EQ(b["total_paise"], 462);
    EXPECT_EQ(b["passengers"], a["passengers"]);
    auto overlap = segment(63, 65);
    EXPECT_EQ(overlap["status"], "WAITLISTED");
    cancel(db, 1, a);
    EXPECT_EQ(status(db, 1, overlap)["status"], "WAITLISTED");
    cancel(db, 1, b);
    EXPECT_EQ(status(db, 1, overlap)["status"], "CONFIRMED");
    EXPECT_EQ(scalar("SELECT count(*) FROM allocations"), 2);
}
TEST_F(Store, EveryIntervalAgainstReference) {
    auto stations = std::array{"HWH", "BWN", "DGR", "ASN", "DHN"};
    for (size_t a = 0; a < 4; ++a)
        for (size_t b = a + 1; b <= 4; ++b) {
            auto ticket = book(db, 1, trip(stations[a], stations[b]));
            for (size_t c = 0; c < 4; ++c)
                for (size_t d = c + 1; d <= 4; ++d) {
                    auto t = resolve(db, trip(stations[c], stations[d]));
                    EXPECT_EQ(availability(db, t)["available"], b <= c || d <= a ? 1 : 0);
                }
            cancel(db, 1, ticket);
        }
}
TEST_F(Store, GroupAtomicityAndEligibleFIFO) {
    auto reserve = [&](int n) { return book(db, 1, trip("HWH", "DHN", n, "SL")); };
    auto a = reserve(3), b = reserve(1), group = reserve(2), one = reserve(1), last = reserve(1);
    EXPECT_EQ(group["position"], 1);
    EXPECT_EQ(last["position"], 3);
    EXPECT_EQ(scalar("SELECT count(*) FROM allocations"), 16);
    cancel(db, 1, b);
    EXPECT_EQ(status(db, 1, group)["status"], "WAITLISTED");
    EXPECT_EQ(status(db, 1, one)["status"], "CONFIRMED");
    EXPECT_EQ(status(db, 1, last)["position"], 2);
    cancel(db, 1, a);
    EXPECT_EQ(status(db, 1, group)["status"], "CONFIRMED");
    EXPECT_EQ(status(db, 1, last)["status"], "CONFIRMED");
    EXPECT_THROW(cancel(db, 1, a), Error);
    EXPECT_THROW(reserve(5), Error);
    EXPECT_THROW(reserve(0), Error);
    EXPECT_THROW(status(db, 2, a), Error);
    EXPECT_THROW(cancel(db, 2, last), Error);
}
TEST_F(Store, NoPartialAllocationWhenOneFree) {
    auto full = book(db, 1, trip("HWH", "DHN", 3, "SL"));
    auto w = book(db, 1, trip("HWH", "DHN", 2, "SL"));
    EXPECT_EQ(w["status"], "WAITLISTED");
    EXPECT_EQ(scalar("SELECT count(*) FROM allocations"), 12);
    EXPECT_EQ(scalar("SELECT count(*) FROM allocations WHERE booking=2"), 0);
    cancel(db, 1, w);
    cancel(db, 1, full);
    EXPECT_EQ(status(db, 1, w)["status"], "CANCELLED");
}
TEST_F(Store, DispatcherAndSession) {
    Dispatcher dispatcher{db, 60};
    Json request = {{"version", 1},
                    {"request_id", "a"},
                    {"operation", "login"},
                    {"payload", {{"username", "bob"}, {"password", "password-1234"}}}};
    register_user(db, request["payload"]);
    auto out = dispatcher.handle(request.dump());
    ASSERT_EQ(out["success"], true);
    request["session"] = out["data"]["session"];
    request["operation"] = "add_train";
    EXPECT_EQ(dispatcher.handle(request.dump())["error"]["code"], "FORBIDDEN");
    db.execute("UPDATE sessions SET expires=0");
    EXPECT_EQ(dispatcher.handle(request.dump())["error"]["code"], "AUTH");
    request["version"] = 2;
    EXPECT_EQ(dispatcher.handle(request.dump())["error"]["code"], "INVALID");
    EXPECT_EQ(dispatcher.handle("[]")["success"], false);
    EXPECT_THROW(parse_request(std::string(25, '[')), Error);
}
TEST(Pool, BoundsExceptionsAndDrain) {
    EXPECT_THROW(Pool(0, 1), std::invalid_argument);
    std::promise<void> started, release;
    std::future<void> future;
    {
        Pool pool(1, 1);
        ASSERT_TRUE(pool.submit(std::packaged_task<void()>([&] {
            started.set_value();
            release.get_future().wait();
        })));
        started.get_future().wait();
        std::packaged_task<void()> bad([] { throw std::logic_error("test"); });
        future = bad.get_future();
        EXPECT_TRUE(pool.submit(std::move(bad)));
        EXPECT_FALSE(pool.submit(std::packaged_task<void()>([] {})));
        pool.close();
        EXPECT_FALSE(pool.submit(std::packaged_task<void()>([] {})));
        release.set_value();
    }
    EXPECT_THROW(future.get(), std::logic_error);
}
TEST(Protocol, ShortWritesAndCoalescing) {
    int fds[2];
    ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0, fds), 0);
    Socket a(fds[0]), b(fds[1]);
    int small = 1024;
    ASSERT_EQ(setsockopt(a.get(), SOL_SOCKET, SO_SNDBUF, &small, sizeof small), 0);
    std::string payload(max_frame, 'x');
    auto sender = std::async(std::launch::async, [&] {
        send_frame(a.get(), payload, 5000);
        send_frame(a.get(), "{}", 5000);
    });
    EXPECT_EQ(receive_frame(b.get(), 5000), payload);
    EXPECT_EQ(receive_frame(b.get(), 5000), "{}");
    sender.get();
    EXPECT_THROW(receive_frame(b.get(), 10), Error);
    EXPECT_THROW(send_frame(b.get(), payload + "x", 100), Error);
}
} // namespace rs
