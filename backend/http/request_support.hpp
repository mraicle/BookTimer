#pragma once

#include "auth/accounts.hpp"
#include "http/responses.hpp"

#include <initializer_list>

namespace booktimer {
struct Config;
}

namespace booktimer::http {

struct RequestError {
    int status;
    const char* code;
    const char* message;
    const char* field = "";
};

struct RequestOrigin {
    explicit RequestOrigin(std::uint16_t port);
    std::string host;
    std::string origin;
};

struct SessionRequest {
    Database database;
    Transaction transaction;
    auth::Account account;

    SessionRequest(const Config& config, std::string_view token, auth::Access required, const crow::request& request);
};

void check_origin(const RequestOrigin& origin, const crow::request& request);
std::string cookie_token(const crow::request& request);
std::string protected_token(const RequestOrigin& origin, const crow::request& request, bool write = false);
[[noreturn]] void invalid(const char* field, const char* message);
crow::json::rvalue json_object(const crow::request& request,
                               std::initializer_list<std::string_view> allowed, bool strings_only = true);
std::string string_field(const crow::json::rvalue& body, const char* field);
std::int64_t integer_field(const crow::json::rvalue& body, const char* field, std::int64_t maximum);
std::int64_t positive_number(std::string_view text, const char* field, std::int64_t maximum);
void validate_query_encoding(std::string_view query);
crow::response success(crow::json::wvalue data, int status = 200);

template <typename Handler>
crow::response checked_request(const RequestOrigin& origin, const crow::request& request, Handler handler) {
    try {
        if (request.headers.count("Host") != 1 || request.get_header_value("Host") != origin.host) {
            throw RequestError{400, "INVALID_HOST", "Use the configured BookTimer loopback address."};
        }
        if ((request.method == crow::HTTPMethod::Get || request.method == crow::HTTPMethod::Head) && !request.body.empty()) {
            throw RequestError{400, "BAD_REQUEST", "This endpoint does not accept a body."};
        }
        return handler();
    } catch (const RequestError& issue) {
        auto response = error(issue.status, issue.code, issue.message, issue.field);
        if (issue.status == 429) response.set_header("Retry-After", std::string_view(issue.code) == "AUTH_BUSY" ? "1" : "60");
        return response;
    }
}

}
