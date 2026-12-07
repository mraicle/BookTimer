#include "config.hpp"

#include <charconv>
#include <cstdlib>
#include <stdexcept>
#include <string_view>

namespace booktimer {
namespace {

std::filesystem::path cover_directory() {
#ifdef _WIN32
    if (const auto* path = _wgetenv(L"BOOKTIMER_COVER_DIR"); path && *path) return path;
    if (const auto* local = _wgetenv(L"LOCALAPPDATA"); local && *local) return std::filesystem::path(local) / "BookTimer" / "covers";
#else
    if (const auto* path = std::getenv("BOOKTIMER_COVER_DIR"); path && *path) return path;
    if (const auto* data = std::getenv("XDG_DATA_HOME"); data && *data) return std::filesystem::path(data) / "booktimer" / "covers";
    if (const auto* home = std::getenv("HOME"); home && *home) return std::filesystem::path(home) / ".local" / "share" / "booktimer" / "covers";
#endif
    throw std::invalid_argument("Set BOOKTIMER_COVER_DIR to a private cover storage directory.");
}

unsigned bounded_setting(const char* name, unsigned fallback, unsigned maximum, const char* error) {
    const auto* value = std::getenv(name);
    if (!value) return fallback;
    const std::string_view text(value);
    unsigned number = 0;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, number);
    if (result.ec != std::errc{} || result.ptr != end || number == 0 || number > maximum) {
        throw std::invalid_argument(error);
    }
    return number;
}

}

Config configuration_from_environment() {
    Config config{std::filesystem::path("data") / "booktimer.sqlite3"};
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
    config.cover_directory = std::filesystem::absolute(cover_directory());

    config.port = static_cast<std::uint16_t>(bounded_setting("BOOKTIMER_PORT", config.port, 65535,
        "BOOKTIMER_PORT must be a number between 1 and 65535."));
    config.login_attempts = bounded_setting("BOOKTIMER_LOGIN_ATTEMPTS", config.login_attempts, 120,
        "BOOKTIMER_LOGIN_ATTEMPTS must be a number between 1 and 120.");
    config.invitation_hours = bounded_setting("BOOKTIMER_INVITATION_HOURS", config.invitation_hours, 168,
        "BOOKTIMER_INVITATION_HOURS must be a number between 1 and 168.");
    return config;
}

}
