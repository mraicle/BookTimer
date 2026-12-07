#pragma once

#include <cstdint>
#include <filesystem>

namespace booktimer {

struct Config {
    std::filesystem::path database_path;
    std::uint16_t port = 8080;
    unsigned login_attempts = 20;
    unsigned invitation_hours = 24;
    std::filesystem::path cover_directory;
};

Config configuration_from_environment();

}
