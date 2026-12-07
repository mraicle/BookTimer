#include "http/request_support.hpp"
#include "auth/security.hpp"
#include "config.hpp"

#include <algorithm>
#include <charconv>
#include <set>

namespace booktimer::http {

using crow::json::rvalue;

RequestOrigin::RequestOrigin(std::uint16_t port)
    : host(port == 80 ? "127.0.0.1" : "127.0.0.1:" + std::to_string(port)), origin("http://" + host) {}

void check_origin(const RequestOrigin& origin, const crow::request& request) {
    if (request.headers.count("Origin") != 1 || request.get_header_value("Origin") != origin.origin) {
        throw RequestError{403, "ORIGIN_REJECTED", "Use the BookTimer origin for this request."};
    }
}

[[noreturn]] void invalid(const char* field, const char* message) {
    throw RequestError{422, "VALIDATION_ERROR", message, field};
}

rvalue json_object(const crow::request& request, std::initializer_list<std::string_view> allowed, bool strings_only) {
    if (request.body.size() > 8192) throw RequestError{413, "BODY_TOO_LARGE", "The request is too large."};
    auto type = request.get_header_value("Content-Type");
    if (request.headers.count("Content-Type") != 1 ||
        (type != "application/json" && type != "application/json; charset=utf-8")) {
        throw RequestError{415, "UNSUPPORTED_MEDIA_TYPE", "Send an application/json request."};
    }
    auto object = crow::json::load(request.body);
    if (!object || object.t() != crow::json::type::Object) {
        throw RequestError{400, "BAD_REQUEST", "Send a valid JSON object."};
    }
    std::set<std::string> seen;
    for (const auto& field : object.keys()) {
        if (!seen.insert(field).second) throw RequestError{400, "BAD_REQUEST", "JSON fields must be unique."};
        if (std::find(allowed.begin(), allowed.end(), field) == allowed.end()) {
            invalid("", "The request contains an unsupported field.");
        }
        if (strings_only && object[field].t() != crow::json::type::String) invalid("", "All supplied fields must be strings.");
    }
    return object;
}

std::string string_field(const rvalue& body, const char* field) {
    if (!body.has(field)) invalid(field, "This field is required.");
    return std::string(body[field].s());
}

std::int64_t integer_field(const rvalue& body, const char* field, std::int64_t maximum) {
    using crow::json::num_type;
    using crow::json::type;
    if (!body.has(field)) invalid(field, "This field is required.");
    const auto& value = body[field];
    if (value.t() != type::Number || (value.nt() != num_type::Signed_integer && value.nt() != num_type::Unsigned_integer)) {
        invalid(field, "Enter a whole number.");
    }
    // Crow saturates on integer overflow. Read unsigned input before checking the signed bound.
    if (value.nt() == num_type::Unsigned_integer) {
        const auto number = value.u();
        if (number <= static_cast<std::uint64_t>(maximum)) return static_cast<std::int64_t>(number);
    } else if (value.i() == 0) {
        return 0; // JSON also permits negative zero.
    }
    invalid(field, "The whole number is outside the allowed range.");
}

std::int64_t positive_number(std::string_view text, const char* field, std::int64_t maximum) {
    std::int64_t number = 0;
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, number);
    if (parsed.ec != std::errc{} || parsed.ptr != end || number < 1 || number > maximum) {
        invalid(field, "Enter a positive whole number within the allowed range.");
    }
    return number;
}

void validate_query_encoding(std::string_view query) {
    if (query.find('#') != std::string_view::npos) invalid("", "Use a URL-encoded query.");
    for (auto index = query.find('%'); index != std::string_view::npos; index = query.find('%', index + 3)) {
        if (query.size() - index < 3) invalid("", "Use a URL-encoded query.");
        const auto end = query.data() + index + 3;
        unsigned byte = 0;
        const auto decoded = std::from_chars(query.data() + index + 1, end, byte, 16);
        if (decoded.ec != std::errc{} || decoded.ptr != end || byte == 0) invalid("", "Use a URL-encoded query.");
    }
}

std::string cookie_token(const crow::request& request) {
    constexpr std::string_view cookie_name = "booktimer_session";
    if (request.headers.count("Cookie") != 1) return {};
    std::string_view cookies = request.get_header_value("Cookie");
    std::string token;
    bool seen = false;
    while (!cookies.empty()) {
        const auto next = cookies.find(';');
        const auto segment = cookies.substr(0, next);
        const auto equal = segment.find('=');
        if (equal != std::string_view::npos && auth::trim(segment.substr(0, equal)) == cookie_name) {
            if (seen) return {};
            seen = true;
            token = auth::trim(segment.substr(equal + 1));
        }
        if (next == std::string_view::npos) break;
        cookies.remove_prefix(next + 1);
    }
    return auth::valid_token(token) ? token : std::string{};
}

SessionRequest::SessionRequest(const Config& config, std::string_view token, auth::Access required, const crow::request& request)
    : database(config.database_path, Database::Mode::read_write), transaction(database) {
    auto found = auth::authenticate(database, token);
    if (!found) throw RequestError{401, "AUTH_REQUIRED", "Sign in to continue."};
    if (request.headers.count("X-BookTimer-Account") &&
        (request.headers.count("X-BookTimer-Account") != 1 ||
         request.get_header_value("X-BookTimer-Account") != std::to_string(found->id))) {
        throw RequestError{409, "ACCOUNT_CHANGED", "The signed-in account has changed."};
    }
    if (!auth::permits(*found, required)) throw RequestError{403, "FORBIDDEN", "This account cannot access that resource."};
    account = std::move(*found);
}

std::string protected_token(const RequestOrigin& origin, const crow::request& request, bool write) {
    if (write) check_origin(origin, request);
    const auto token = cookie_token(request);
    if (token.empty()) throw RequestError{401, "AUTH_REQUIRED", "Sign in to continue."};
    if (write && (request.headers.count("X-CSRF-Token") != 1 ||
                  !auth::csrf_matches(request.get_header_value("X-CSRF-Token"), token))) {
        throw RequestError{403, "CSRF_REJECTED", "Refresh your session details and try again."};
    }
    return token;
}

crow::response success(crow::json::wvalue data, int status) {
    return json_response(status, crow::json::wvalue{{"data", std::move(data)}});
}

}
