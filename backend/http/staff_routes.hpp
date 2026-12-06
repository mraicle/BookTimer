#pragma once

#include <crow.h>

#include <string_view>

namespace booktimer {
struct Config;
void add_staff_routes(crow::SimpleApp& app, const Config& config);
void add_notification_routes(crow::SimpleApp& app, const Config& config);
const char* phase6f_allowed_methods(std::string_view path);
}
