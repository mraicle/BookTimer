#pragma once

#include <crow.h>

#include <string_view>

namespace booktimer {
struct Config;
void add_study_plan_routes(crow::SimpleApp& app, const Config& config);
const char* study_plan_allowed_methods(std::string_view path);
}
