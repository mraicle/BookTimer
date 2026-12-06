#include "http/service_support.hpp"
#include "auth/security.hpp"

#include <algorithm>
#include <limits>
#include <set>

namespace booktimer::http {

void check_query(const crow::request& req, std::initializer_list<std::string_view> allowed) {
    const auto question = req.raw_url.find('?');
    if (question == std::string::npos || question + 1 == req.raw_url.size()) return;
    validate_query_encoding(std::string_view(req.raw_url).substr(question + 1));
    std::set<std::string> seen;
    for (const auto& key : req.url_params.keys()) {
        if (std::find(allowed.begin(), allowed.end(), key) == allowed.end() || !seen.insert(key).second) {
            invalid("", "Use supported query parameters, each at most once.");
        }
    }
}

Pagination paginate(const crow::request& req) {
    const auto size = req.url_params.get("pageSize");
    const auto page = req.url_params.get("page");
    const auto per_page = size ? positive_number(size, "pageSize", 100) : 20;
    return {page ? positive_number(page, "page", std::numeric_limits<std::int64_t>::max() / per_page) : 1, per_page};
}

std::string_view query_value(const crow::request& req, const char* key) {
    const auto value = req.url_params.get(key);
    return value ? std::string_view(value) : std::string_view{};
}

std::string query_text(const crow::request& req, const char* key, std::size_t limit) {
    auto value = auth::trim(query_value(req, key));
    if (!value.empty() && !auth::valid_profile_text(value, limit)) invalid(key, "Enter valid text within the field length limit.");
    return value;
}

std::string required_text(const crow::json::rvalue& body, const char* key, std::size_t limit) {
    auto value = auth::trim(string_field(body, key));
    if (!auth::valid_profile_text(value, limit)) invalid(key, "Enter nonempty text within the field length limit.");
    return value;
}

std::int64_t resource_id(std::string_view id) {
    return positive_number(id, "id", std::numeric_limits<std::int64_t>::max());
}

crow::json::wvalue nullable(std::string_view text) {
    if (text.empty()) return nullptr;
    return std::string(text);
}

crow::json::wvalue nullable_id(std::int64_t id) {
    return id > 0 ? crow::json::wvalue(id) : crow::json::wvalue(nullptr);
}

crow::response page_response(crow::json::wvalue::list rows, Pagination paging, std::int64_t total) {
    using crow::json::wvalue;
    return json_response(200, wvalue{{"data", std::move(rows)},
        {"pagination", wvalue{{"page", paging.page}, {"pageSize", paging.size}, {"total", total}}}});
}

}
