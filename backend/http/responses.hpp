#pragma once

#include <crow.h>
#include <string_view>

namespace booktimer::http {

inline crow::response safe_response(crow::response response) {
    response.set_header("Cache-Control", "no-store");
    response.set_header("X-Content-Type-Options", "nosniff");
    return response;
}

inline crow::response json_response(int status, crow::json::wvalue body) {
    return safe_response(crow::response(status, std::move(body)));
}

inline crow::response error(int status, const char* code, const char* message, std::string_view field = {}) {
    crow::json::wvalue::object fields;
    if (!field.empty()) fields.emplace(std::string(field), message);
    return json_response(status, crow::json::wvalue{{"error", crow::json::wvalue{
        {"code", code}, {"message", message}, {"fields", std::move(fields)}
    }}});
}

}
