#include "railsync/protocol/protocol.hpp"
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <termios.h>
#include <unistd.h>
namespace {
using namespace rs;
struct EndOfInput {};
std::string ask(const std::string& label, bool secret = false) {
    std::cout << label << "> " << std::flush;
    termios old{};
    bool hide = secret && tcgetattr(STDIN_FILENO, &old) == 0;
    if (hide) {
        auto settings = old;
        settings.c_lflag &= ~static_cast<tcflag_t>(ECHO);
        if (tcsetattr(STDIN_FILENO, TCSANOW, &settings) != 0)
            throw Error("TTY", "Cannot disable echo");
    }
    std::string line;
    bool ok = static_cast<bool>(std::getline(std::cin, line));
    if (hide) {
        tcsetattr(STDIN_FILENO, TCSANOW, &old);
        std::cout << '\n';
    }
    if (!ok)
        throw EndOfInput{};
    return line;
}
Json prompt(const std::string& op) {
    Json p = Json::object();
    if (op == "register" || op == "login") {
        p["username"] = ask("Username");
        p["password"] = ask("Password (10+ bytes)", true);
    } else if (op == "search" || op == "availability" || op == "book_ticket") {
        if (op == "search")
            p["date"] = ask("Train date YYYY-MM-DD");
        else
            p["journey_id"] = std::stoll(ask("Journey ID"));
        p["source"] = ask("From station code");
        p["destination"] = ask("To station code");
        auto category = ask(op == "search" ? "Class (empty for all)" : "Class");
        if (!category.empty())
            p["class"] = category;
        if (op == "book_ticket") {
            p["passengers"] = Json::array();
            std::istringstream names(ask("Passenger names, comma separated"));
            for (std::string name; std::getline(names, name, ',');)
                p["passengers"].push_back({{"name", name}});
        }
    } else if (op == "pnr" || op == "cancel")
        p["pnr"] = ask("PNR");
    else if (op == "history") {
        auto before = ask("Before booking ID (empty for latest)");
        if (!before.empty())
            p["before"] = std::stoll(before);
    } else if (op == "add_station") {
        p["station"] = ask("Station code");
        p["name"] = ask("Station name");
    } else if (op == "add_train" || op == "update_train" || op == "route" || op == "set_route" ||
               op == "create_journey") {
        p["train"] = ask("Train code");
        if (op == "set_route") {
            p["stops"] = Json::array();
            while (true) {
                auto station = ask("Station code (empty to finish)");
                if (station.empty())
                    break;
                auto a = std::stoll(ask("Arrival minutes since midnight"));
                auto d = std::stoll(ask("Departure minutes since midnight"));
                p["stops"].push_back({{"station", station}, {"arrival", a}, {"departure", d}});
            }
        } else if (op == "create_journey") {
            p["date"] = ask("Train date YYYY-MM-DD");
            p["coaches"] = Json::array();
            while (true) {
                auto coach = ask("Coach code (empty to finish)");
                if (coach.empty())
                    break;
                auto category = ask("Class");
                auto count = std::stoll(ask("Seats"));
                auto fare = std::stoll(ask("Fare in paise per segment"));
                p["coaches"].push_back({{"coach", coach},
                                        {"class", category},
                                        {"capacity", count},
                                        {"fare_paise", fare}});
            }
        } else if (op != "route")
            p["name"] = ask("Train name");
    }
    return p;
}
void display(const std::string& op, const Json& data) {
    if (op == "search") {
        std::cout << "Journey Train       Class   Dep(min) Arr(min) Free    Paise     Service\n";
        for (const auto& row : data) {
            std::cout << std::left << std::setw(8) << row.at("journey_id").get<Id>()
                      << std::setw(12) << row.at("train").get<std::string>() << std::setw(8)
                      << row.at("class").get<std::string>() << std::setw(9)
                      << row.at("departure").get<Id>() << std::setw(9)
                      << row.at("arrival").get<Id>() << std::setw(8)
                      << row.at("available").get<Id>() << std::setw(10)
                      << row.at("fare_paise").get<Id>() << row.at("name").get<std::string>()
                      << '\n';
        }
        if (data.empty())
            std::cout << "No matching services\n";
    } else if (data.empty())
        std::cout << "Done\n";
    else
        std::cout << data.dump(2) << '\n';
}
void interactive(const std::string& host, int port) {
    std::string token;
    bool admin = false;
    std::vector<std::string> actions = {"exit",         "register",    "login",  "search",
                                        "availability", "book_ticket", "cancel", "pnr",
                                        "history",      "logout",      "route"};
    std::vector<std::string> management = {"back",         "add_station", "add_train",
                                           "update_train", "set_route",   "create_journey",
                                           "metrics"};
    int request = 0;
    while (true) {
        try {
            std::cout << "\nRailSync Reservation\n1 Register     2 Login    3 Search trains    4 "
                         "Availability\n"
                         "5 Book ticket  6 Cancel   7 PNR status       8 History\n9 Logout      10 "
                         "Route    0 Exit\n";
            if (admin)
                std::cout << "11 Administration\n";
            auto n = std::stoul(ask("Choice"));
            if (!n)
                return;
            std::string op;
            if (n == 11 && admin) {
                std::cout << "1 Add station   2 Add train  3 Rename train  4 Route and "
                             "timetable\n5 Create journey and coaches  6 Metrics  0 Back\n";
                n = std::stoul(ask("Admin choice"));
                if (!n)
                    continue;
                op = management.at(n);
            } else
                op = actions.at(n);
            auto payload = prompt(op);
            auto socket = Socket::connect_to(host, port);
            auto r = call(socket.get(), std::to_string(++request), op, payload, token);
            if (!r.at("success").get<bool>()) {
                std::cout << r.at("error").dump() << '\n';
                continue;
            }
            auto& data = r.at("data");
            if (op == "login") {
                token = data.at("session").get<std::string>();
                admin = data.at("role") == "ADMIN";
                data.erase("session");
            } else if (op == "logout") {
                token.clear();
                admin = false;
            }
            display(op, data);
        } catch (const Error& e) {
            std::cerr << e.what() << ". Check history if the booking result is uncertain.\n";
        } catch (const std::exception&) {
            std::cerr << "Invalid choice or value\n";
        }
    }
}
} // namespace
int main(int argc, char** argv) {
    using namespace rs;
    try {
        std::string host = "127.0.0.1";
        int port = 7575, i = 1;
        while (i < argc) {
            std::string arg = argv[i];
            if (arg == "--host" && i + 1 < argc)
                host = argv[++i];
            else if (arg == "--port" && i + 1 < argc)
                port = std::stoi(argv[++i]);
            else if (arg == "--help") {
                std::cout << "railsync_client [--host IPv4] [--port N] [operation [JSON|-]]\nRead "
                             "session from RAILSYNC_SESSION. Use - for stdin.\n";
                return 0;
            } else
                break;
            ++i;
        }
        if (i == argc) {
            interactive(host, port);
            return 0;
        }
        std::string op = argv[i++];
        std::string input = i < argc ? argv[i] : "{}";
        if (input == "-")
            std::getline(std::cin, input);
        auto p = Json::parse(input);
        auto socket = Socket::connect_to(host, port);
        const char* token = std::getenv("RAILSYNC_SESSION");
        auto r = call(socket.get(), "cli", op, p, token ? token : "");
        std::cout << r.dump() << std::endl;
        return r.at("success").get<bool>() ? 0 : 2;
    } catch (const EndOfInput&) {
        return 0;
    } catch (const Error& e) {
        std::cerr << e.code << " " << e.what() << '\n';
    } catch (const std::exception&) {
        std::cerr << "Invalid arguments or JSON\n";
    }
    return 1;
}
