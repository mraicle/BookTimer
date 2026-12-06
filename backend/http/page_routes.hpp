#pragma once

#include <crow.h>

namespace booktimer {
struct Config;
void add_page_routes(crow::SimpleApp& app, const Config& config);
}
