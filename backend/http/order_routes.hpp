#pragma once

#include <crow.h>

#include <string_view>

namespace booktimer {
struct Config;
void add_order_routes(crow::SimpleApp& app, const Config& config);
const char* order_allowed_methods(std::string_view path);
}
