#pragma once

#include <crow.h>
#include <string_view>

namespace booktimer {
struct Config;
void add_catalog_routes(crow::SimpleApp& app, const Config& config);
const char* catalog_allowed_methods(std::string_view path);
}
