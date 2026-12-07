#include "config.hpp"
#include "auth/provision.hpp"
#include "auth/security.hpp"
#include "database/database.hpp"
#include "http/routes.hpp"
#ifdef _WIN32
#include "maintenance/windows.hpp"
#endif

#include <iostream>

int main(int argc, char** argv) {
    const std::string_view mode = argc == 2 ? argv[1] : "";
    const bool provision = mode == "provision-owner";
#ifdef _WIN32
    if (booktimer::maintenance::command(mode)) {
        try {
            const auto installation = booktimer::maintenance::installation_directory();
            const booktimer::maintenance::InstallationLock lock(installation);
            booktimer::auth::initialize_security();
            booktimer::maintenance::run(installation, mode);
            return 0;
        } catch (const std::filesystem::filesystem_error& error) {
            std::string message(error.what());
            message = message.substr(0, message.find(" ["));
            std::cerr << "Maintenance could not access or move a file. Check permissions and close programs using the data directories.\n"
                      << message << '\n';
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
        }
        return 1;
    }
#endif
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

#ifdef _WIN32
    std::unique_ptr<booktimer::maintenance::InstallationLock> lock;
    try {
        const auto installation = booktimer::maintenance::installation_directory();
        if (booktimer::maintenance::uses_installation_database(installation, config.database_path)) {
            lock = std::make_unique<booktimer::maintenance::InstallationLock>(installation);
            if (booktimer::maintenance::restore_pending(installation)) {
                throw std::runtime_error("An interrupted restore must be recovered before starting BookTimer.");
            }
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
#endif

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
