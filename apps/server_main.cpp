#include "railsync/network/server.hpp"
#include "railsync/security/auth.hpp"
#include <fstream>
#include <iostream>
#include <sys/stat.h>
int main(int argc, char** argv) {
    using namespace rs;
    try {
        umask(0077);
        std::string file = "config/server.json", admin;
        bool seed = false, init = false;
        for (int i = 1; i < argc; ++i) {
            std::string arg = argv[i];
            if (arg == "--config" && i + 1 < argc)
                file = argv[++i];
            else if (arg == "--seed")
                seed = true;
            else if (arg == "--init")
                init = true;
            else if (arg == "--admin" && i + 1 < argc)
                admin = argv[++i];
            else
                throw Error("USAGE", "railsync_server [--config FILE] [--seed] [--init] [--admin "
                                     "USER < password-file]");
        }
        std::ifstream input(file);
        if (!input)
            throw Error("CONFIG", "Cannot read configuration");
        Config config(Json::parse(input));
        {
            Database db(config.path, config.busy_ms);
            db.initialize(seed);
            if (!admin.empty()) {
                std::string password;
                if (!std::getline(std::cin, password))
                    throw Error("INPUT", "Read admin password from stdin");
                register_user(db, {{"username", admin}, {"password", password}}, true);
            }
        }
        if (!init && admin.empty())
            serve(config);
        return 0;
    } catch (const Error& e) {
        std::cerr << e.code << " " << e.what() << std::endl;
    } catch (const std::exception&) {
        std::cerr << "Server initialization or execution failed" << std::endl;
    }
    return 1;
}
