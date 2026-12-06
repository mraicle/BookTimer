#include "config.hpp"
#include "auth/provision.hpp"
#include "auth/security.hpp"
#include "database/database.hpp"
#include "http/routes.hpp"

#include <iostream>

int main(int argc, char** argv) {
    const bool provision = argc == 2 && std::string_view(argv[1]) == "provision-owner";
    if (argc != 1 && !provision) {
        std::cerr << "Usage: booktimer [provision-owner]\n";
        return 1;
    }
    booktimer::Config config{};
    try {
        config = booktimer::configuration_from_environment();
    } catch (const std::invalid_argument& error) {
        std::cerr << error.what() << '\n';
        return 1;
    } catch (const std::exception&) {
        std::cerr << "BookTimer configuration could not be read. Check the database path.\n";
        return 1;
    }

    try {
        booktimer::auth::initialize_security();
    } catch (const std::exception&) {
        std::cerr << "BookTimer could not initialize authentication security.\n";
        return 1;
    }

    try {
        booktimer::initialize_database(config.database_path);
        if (!booktimer::database_ready(config.database_path)) {
            throw std::runtime_error("Schema verification failed");
        }
    } catch (const std::exception&) {
        std::cerr << "BookTimer database initialization failed. Check permissions, available disk space, "
                     "and schema compatibility.\n";
        return 1;
    }

    if (provision) return booktimer::provision_initial_owner(config);

    try {
        booktimer::run_http_server(config);
    } catch (const std::exception&) {
        std::cerr << "BookTimer HTTP server could not run. Check whether the loopback port is available.\n";
        return 1;
    }
}
