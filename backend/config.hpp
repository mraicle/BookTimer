#pragma once

#include <cstdint>
#include <filesystem>

namespace booktimer {

struct Config {
    std::filesystem::path database_path;
    std::uint16_t port;
};

Config configuration_from_environment();

}
