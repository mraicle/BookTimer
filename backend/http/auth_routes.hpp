#pragma once

#include <crow.h>

namespace booktimer {
struct Config;
void add_auth_routes(crow::SimpleApp& app, const Config& config);
const char* allowed_methods(const std::string& path);
}
