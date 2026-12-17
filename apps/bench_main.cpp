#include "railsync/protocol/protocol.hpp"
#include "railsync/security/auth.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <latch>
#include <numeric>
#include <sstream>
#include <thread>
namespace {
using namespace rs;
struct Options {
    std::string host = "127.0.0.1", workload = "search", csv = "results.csv";
    int port = 7575, clients = 10, requests = 2000;

    explicit Options(int argc, char** argv) {
        for (int i = 1; i < argc; i += 2) {
            std::string arg = argv[i];
            require(i + 1 < argc, "Missing option value");
            std::string value = argv[i + 1];
            if (arg == "--host")
                host = value;
            else if (arg == "--csv")
                csv = value;
            else if (arg == "--workload")
                workload = value;
            else if (arg == "--port")
                port = std::stoi(value);
            else if (arg == "--clients")
                clients = std::stoi(value);
            else if (arg == "--requests")
                requests = std::stoi(value);
            else
                throw Error("INVALID", "Unknown benchmark option");
        }
        require(port > 0 && port <= 65535 && clients > 0 && clients <= 500 && requests >= clients &&
                    requests <= 10000000,
                "Invalid benchmark settings");
        require(workload == "search" || workload == "booking" || workload == "hot",
                "Choose search, booking or hot");
    }
};

struct Stats {
    int confirmed{}, waiting{}, failed{};
};

std::string account(const Options& o) {
    Json credentials = {{"username", "bench" + random_id(8)}, {"password", random_id(16)}};
    for (std::string op : {"register", "login"}) {
        auto socket = Socket::connect_to(o.host, o.port);
        auto r = call(socket.get(), "setup", op, credentials);
        if (r.at("success") != true)
            throw Error("SETUP", "Cannot create benchmark account");
        if (op == "login")
            return r.at("data").at("session").get<std::string>();
    }
    throw std::logic_error("No login");
}
// Use one connection per request so queued clients can share the fixed worker pool.
void run_client(const Options& o, int index, const std::string& token, Stats& stats,
                std::vector<double>& latency) {
    const bool search = o.workload == "search";
    const bool hot = o.workload == "hot";
    Json payload = {{"source", "HWH"}, {"destination", "DHN"}};
    if (search) {
        payload["date"] = "2030-01-15";
    } else {
        payload["class"] = hot ? "CC" : "SL";
        payload["passengers"] = Json::array({{{"name", "Asha Das"}}});
    }
    // Each client owns a disjoint set of sample indices.
    for (int i = index; i < o.requests; i += o.clients) {
        if (!search)
            payload["journey_id"] = hot ? 1 : 2 + i % 2;
        auto begin = Clock::now();
        try {
            auto socket = Socket::connect_to(o.host, o.port, 30000);
            auto reply = call(socket.get(), std::to_string(i), search ? "search" : "book_ticket",
                              payload, token);
            if (reply.at("success") != true) {
                ++stats.failed;
            } else if (search) {
                if (reply.at("data").empty())
                    ++stats.failed;
            } else {
                const auto& state = reply.at("data").at("status");
                if (state == "CONFIRMED")
                    ++stats.confirmed;
                else if (state == "WAITLISTED")
                    ++stats.waiting;
                else
                    ++stats.failed;
            }
        } catch (const std::exception&) {
            ++stats.failed;
        }
        latency[static_cast<size_t>(i)] =
            std::chrono::duration<double, std::milli>(Clock::now() - begin).count();
    }
}

void report(const Options& o, const Stats& stats, double elapsed, std::vector<double>& latency) {
    std::sort(latency.begin(), latency.end());
    auto mean = std::accumulate(latency.begin(), latency.end(), 0.0) / o.requests;
    auto p95 = latency.at(static_cast<size_t>(std::ceil(o.requests * 0.95)) - 1);
    int completed = o.requests - stats.failed;

    std::ofstream csv(o.csv, std::ios::app);
    if (!csv)
        throw Error("IO", "Cannot open CSV");
    if (csv.tellp() == 0)
        csv << "workload,clients,total,completed,failed,rps,avg_ms,p95_ms,confirmed,waitlisted\n";
    std::ostringstream row;
    row << o.workload << ',' << o.clients << ',' << o.requests << ',' << completed << ','
        << stats.failed << ',' << completed / elapsed << ',' << mean << ',' << p95 << ','
        << stats.confirmed << ',' << stats.waiting << '\n';
    csv << row.str() << std::flush;
    if (!csv)
        throw Error("IO", "CSV write failed");
    std::cout << row.str();
}
} // namespace
int main(int argc, char** argv) {
    try {
        Options o(argc, argv);
        auto token = account(o);
        std::vector<Stats> stats(static_cast<size_t>(o.clients));
        std::vector<double> latency(static_cast<size_t>(o.requests));
        std::latch ready(o.clients), go(1);
        Clock::time_point start;
        std::vector<std::jthread> clients;
        try {
            for (int i = 0; i < o.clients; ++i)
                clients.emplace_back([&, i] {
                    ready.count_down();
                    go.wait();
                    if (start != Clock::time_point{})
                        run_client(o, i, token, stats[static_cast<size_t>(i)], latency);
                });
        } catch (...) {
            go.count_down();
            throw;
        }
        ready.wait();
        start = Clock::now();
        go.count_down();
        clients.clear(); // jthread joins before aggregation.
        auto elapsed = std::chrono::duration<double>(Clock::now() - start).count();
        Stats all;
        for (const auto& s : stats) {
            all.confirmed += s.confirmed;
            all.waiting += s.waiting;
            all.failed += s.failed;
        }
        report(o, all, elapsed, latency);
        return all.failed ? 2 : 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
