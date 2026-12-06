#include "config.hpp"

#include <charconv>
#include <cstdlib>
#include <stdexcept>
#include <string_view>

namespace booktimer {

Config configuration_from_environment() {
    Config config{std::filesystem::path("data") / "booktimer.sqlite3", 8080};
#ifdef _WIN32
    const auto* path = _wgetenv(L"BOOKTIMER_DB_PATH");
#else
    const auto* path = std::getenv("BOOKTIMER_DB_PATH");
#endif
    if (path && *path) config.database_path = path;
    if (config.database_path == ":memory:") {
        throw std::invalid_argument("BOOKTIMER_DB_PATH must point to a persistent file.");
    }
    config.database_path = std::filesystem::absolute(config.database_path);

    if (const auto* value = std::getenv("BOOKTIMER_PORT")) {
        const std::string_view text(value);
        unsigned port = 0;
        const auto end = text.data() + text.size();
        const auto result = std::from_chars(text.data(), end, port);
        if (result.ec != std::errc{} || result.ptr != end || port == 0 || port > 65535) {
            throw std::invalid_argument("BOOKTIMER_PORT must be a number between 1 and 65535.");
        }
        config.port = static_cast<std::uint16_t>(port);
    }
    return config;
}

}
