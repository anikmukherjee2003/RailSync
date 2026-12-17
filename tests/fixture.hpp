#pragma once
#include "railsync/services/catalog.hpp"
#include "railsync/services/dispatcher.hpp"
#include <filesystem>
#include <gtest/gtest.h>
#include <unistd.h>
namespace rs {
class Store : public testing::Test {
    static std::string temporary() {
        char name[] = "/tmp/railsync-test.XXXXXX";
        auto fd = mkstemp(name);
        if (fd < 0)
            throw std::runtime_error("mkstemp");
        close(fd);
        return name;
    }

  protected:
    std::string path = temporary();
    Database db{path};
    void SetUp() override {
        db.initialize(true);
        db.execute("INSERT INTO users VALUES(1,'traveller','unused','PASSENGER')");
    }
    void TearDown() override {
        verify();
        for (std::string suffix : {"", "-wal", "-shm"})
            std::filesystem::remove(path + suffix);
    }
    static Json trip(std::string from = "HWH", std::string to = "DHN", int count = 1,
                     std::string category = "CC") {
        Json names = Json::array();
        for (int i = 0; i < count; ++i)
            names.push_back({{"name", "Priya Sen " + std::to_string(i)}});
        return {{"journey_id", 1},
                {"source", from},
                {"destination", to},
                {"class", category},
                {"passengers", names}};
    }
    Id scalar(const char* sql) {
        auto q = db.query(sql);
        if (!q.next())
            throw std::runtime_error("Missing row");
        return q.number();
    }
    void verify() {
        EXPECT_FALSE(db.query("PRAGMA foreign_key_check").next());
        EXPECT_EQ(scalar(R"(SELECT count(*) FROM (SELECT journey,seat,segment FROM allocations
 GROUP BY journey,seat,segment HAVING count(*)>1))"),
                  0);
        EXPECT_EQ(scalar(R"(SELECT count(*) FROM (
 SELECT p.id FROM passengers p JOIN bookings b ON b.id=p.booking
 LEFT JOIN allocations a ON a.passenger=p.id GROUP BY p.id
 HAVING count(a.segment)<>CASE WHEN b.status='CONFIRMED' THEN b.last-b.first ELSE 0 END
 OR count(DISTINCT a.seat)>1 OR min(a.segment)<b.first OR max(a.segment)>=b.last))"),
                  0);
        EXPECT_EQ(scalar("SELECT count(*) FROM bookings b WHERE NOT EXISTS(SELECT 1 FROM "
                         "passengers WHERE booking=b.id)"),
                  0);
    }
};
} // namespace rs
