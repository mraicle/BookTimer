#pragma once

#include <crow.h>

namespace booktimer {
struct Config;
void add_management_routes(crow::SimpleApp& app, const Config& config);
}
