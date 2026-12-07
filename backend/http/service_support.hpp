#pragma once

#include "http/request_support.hpp"

namespace booktimer::http {

struct Pagination {
    std::int64_t page;
    std::int64_t size;
    std::int64_t offset() const { return (page - 1) * size; }
};

void check_query(const crow::request& req, std::initializer_list<std::string_view> allowed);
Pagination paginate(const crow::request& req);
std::string_view query_value(const crow::request& req, const char* key);
std::string query_text(const crow::request& req, const char* key, std::size_t limit);
std::string required_text(const crow::json::rvalue& body, const char* key, std::size_t limit);
std::int64_t resource_id(std::string_view id);
crow::json::wvalue nullable(std::string_view text);
crow::json::wvalue nullable_id(std::int64_t id);
crow::response page_response(crow::json::wvalue::list rows, Pagination paging, std::int64_t total);

template <typename Action>
crow::response service_request(const Config& config, const RequestOrigin& origin, const crow::request& request,
                               auth::Access access, Action action) {
    return checked_request(origin, request, [&] {
        const bool write = request.method != crow::HTTPMethod::Get && request.method != crow::HTTPMethod::Head;
        SessionRequest session(config, protected_token(origin, request, write), access, request);
        auto response = action(session);
        session.transaction.commit();
        return response;
    });
}

}
