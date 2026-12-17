#include "railsync/protocol/protocol.hpp"
#include "railsync/security/auth.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <latch>
#include <numeric>
#include <random>
#include <sstream>
#include <thread>
namespace {
using namespace rs;
struct Options {
    std::string host = "127.0.0.1", workload = "mixed", csv = "results.csv";
    int port = 7575, clients = 10, requests = 1000, seconds = 0, seed = 42, hot = 0,
        search_pct = -1, workers = 0;
    explicit Options(int argc, char** argv) {
        bool specified = false;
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
            else if (arg == "--workers")
                workers = std::stoi(value);
            else if (arg == "--clients")
                clients = std::stoi(value);
            else if (arg == "--requests") {
                requests = std::stoi(value);
                specified = true;
            } else if (arg == "--seconds")
                seconds = std::stoi(value);
            else if (arg == "--seed")
                seed = std::stoi(value);
            else if (arg == "--contention")
                hot = std::stoi(value);
            else if (arg == "--search-pct")
                search_pct = std::stoi(value);
            else
                throw Error("INVALID", "Unknown benchmark option");
        }
        require(port > 0 && port <= 65535 && clients > 0 && clients <= 2000 && requests > 0 &&
                    requests <= 1000000000 && seconds >= 0 && seconds <= 86400 && hot >= 0 &&
                    hot <= 100 && search_pct >= -1 && search_pct <= 100,
                "Invalid benchmark settings");
        if (seconds && !specified)
            requests = 1000000000;
        require(workload == "search" || workload == "booking" || workload == "mixed" ||
                    workload == "hot" || workload == "churn",
                "Unknown workload");
        if (search_pct < 0)
            search_pct = workload == "search"    ? 95
                         : workload == "mixed"   ? 50
                         : workload == "booking" ? 10
                                                 : 0;
        if (workload == "hot")
            hot = 100;
    }
};
struct Stats {
    std::vector<double> samples;
    int searches{}, confirmed{}, waiting{}, cancels{}, errors{}, busy{};
    void merge(const Stats& other) {
        samples.insert(samples.end(), other.samples.begin(), other.samples.end());
        searches += other.searches;
        confirmed += other.confirmed;
        waiting += other.waiting;
        cancels += other.cancels;
        errors += other.errors;
        busy += other.busy;
    }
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
void run_client(const Options& o, int index, const std::string& token, Clock::time_point start,
                Stats& stats) {
    std::mt19937 rng(static_cast<unsigned>(o.seed) + static_cast<unsigned>(index));
    std::string pending;
    for (int i = index; i < o.requests; i += o.clients) {
        if (o.seconds && Clock::now() - start >= std::chrono::seconds(o.seconds))
            break;
        Json p = {{"source", "HWH"}, {"destination", "DHN"}};
        std::string op;
        if (o.workload == "churn" && !pending.empty()) {
            op = "cancel";
            p = {{"pnr", pending}};
            pending.clear();
        } else if (static_cast<int>(rng() % 100) < o.search_pct) {
            op = "search";
            p["date"] = "2030-01-15";
        } else {
            op = "book_ticket";
            bool hot = static_cast<int>(rng() % 100) < o.hot;
            p["journey_id"] = hot ? 1 : 2 + rng() % 2;
            p["class"] = hot ? "CC" : "SL";
            p["passengers"] = Json::array({{{"name", "Asha Das"}}});
        }
        auto begin = Clock::now();
        try {
            auto socket = Socket::connect_to(o.host, o.port, 30000);
            auto r = call(socket.get(), std::to_string(i), op, p, token);
            if (!r.at("success").get<bool>()) {
                ++stats.errors;
                if (r.at("error").at("code") == "BUSY")
                    ++stats.busy;
            } else if (op == "search") {
                if (r.at("data").empty())
                    ++stats.errors;
                else
                    ++stats.searches;
            } else if (op == "cancel")
                ++stats.cancels;
            else {
                auto& data = r.at("data");
                if (data.at("status") == "CONFIRMED")
                    ++stats.confirmed;
                else if (data.at("status") == "WAITLISTED")
                    ++stats.waiting;
                else
                    ++stats.errors;
                if (o.workload == "churn")
                    pending = data.at("pnr").get<std::string>();
            }
        } catch (const std::exception&) {
            ++stats.errors;
        }
        stats.samples.push_back(
            std::chrono::duration<double, std::milli>(Clock::now() - begin).count());
    }
}
void report(const Options& o, Stats& stats, double elapsed) {
    auto& v = stats.samples;
    require(!v.empty(), "No samples");
    std::sort(v.begin(), v.end());
    auto count = static_cast<double>(v.size());
    auto percentile = [&](double f) { return v.at(static_cast<size_t>(std::ceil(count * f)) - 1); };
    std::ofstream csv(o.csv, std::ios::app);
    if (!csv)
        throw Error("IO", "Cannot open CSV");
    if (csv.tellp() == 0)
        csv << "workload,workers,clients,seed,search_pct,hot_pct,attempts,completed,searches,"
               "confirmed,waitlisted,cancelled,errors,busy,seconds,rps,confirmed_per_s,avg_ms,p50_"
               "ms,p95_ms,p99_ms,max_ms,error_pct\n";
    std::ostringstream row;
    row << o.workload << ',' << o.workers << ',' << o.clients << ',' << o.seed << ','
        << o.search_pct << ',' << o.hot << ',' << v.size() << ','
        << v.size() - static_cast<size_t>(stats.errors) << ',' << stats.searches << ','
        << stats.confirmed << ',' << stats.waiting << ',' << stats.cancels << ',' << stats.errors
        << ',' << stats.busy << ',' << elapsed << ',' << (count - stats.errors) / elapsed << ','
        << stats.confirmed / elapsed << ',' << std::accumulate(v.begin(), v.end(), 0.0) / count
        << ',' << percentile(.5) << ',' << percentile(.95) << ',' << percentile(.99) << ','
        << v.back() << ',' << 100.0 * stats.errors / count << '\n';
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
        std::latch ready(o.clients), go(1);
        Clock::time_point start;
        std::vector<std::jthread> clients;
        try {
            for (int i = 0; i < o.clients; ++i)
                clients.emplace_back([&, i] {
                    ready.count_down();
                    go.wait();
                    if (start != Clock::time_point{})
                        run_client(o, i, token, start, stats[static_cast<size_t>(i)]);
                });
        } catch (...) {
            go.count_down();
            throw;
        }
        ready.wait();
        start = Clock::now();
        go.count_down();
        clients.clear();
        auto elapsed = std::chrono::duration<double>(Clock::now() - start).count();
        Stats all;
        for (const auto& s : stats)
            all.merge(s);
        report(o, all, elapsed);
        return all.errors ? 2 : 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
