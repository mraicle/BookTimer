#include "http/staff_routes.hpp"
#include "config.hpp"
#include "http/service_support.hpp"
#include "notifications/notifications.hpp"
#include "orders/orders.hpp"

namespace booktimer {
namespace {

using crow::HTTPMethod;
using crow::json::rvalue;
using crow::json::type;
using crow::json::wvalue;

wvalue prefs_json(notifications::Preferences preferences) {
    return wvalue{{"restockAlerts", preferences.restock_alerts}, {"inventoryAlerts", preferences.inventory_alerts}};
}

bool boolean_field(const rvalue& body, const char* key) {
    const auto value = body[key].t();
    if (value != type::True && value != type::False) http::invalid(key, "Use a JSON boolean.");
    return value == type::True;
}

void require_empty(const crow::request& req) {
    if (!req.body.empty()) throw http::RequestError{400, "BAD_REQUEST", "This endpoint does not accept a body."};
}

}

void add_notification_routes(crow::SimpleApp& app, const Config& config) {
    const http::RequestOrigin origin(config.port);
    CROW_ROUTE(app, "/api/notifications")([&config, origin](const crow::request& req) {
        return http::service_request(config, origin, req, auth::Access::authenticated, [&](const auto& session) {
            http::check_query(req, {"unread", "page", "pageSize"});
            const auto unread = http::query_value(req, "unread");
            if (!unread.empty() && unread != "true" && unread != "false") http::invalid("unread", "Use true or false.");
            const auto paging = http::paginate(req);
            notifications::evaluate_overdue(session.database, orders::format_timestamp(orders::clock_now()));
            const auto feed = notifications::list(session.database, session.account.id, unread == "true", paging.size, paging.offset());
            wvalue::list entries;
            for (const auto& item : feed.entries) {
                entries.emplace_back(wvalue{{"id", item.id}, {"type", item.type}, {"title", item.title}, {"message", item.message},
                    {"orderId", http::nullable_id(item.order_id)}, {"bookId", http::nullable_id(item.book_id)},
                    {"createdAt", item.created_at}, {"readAt", http::nullable(item.read_at)}, {"read", !item.read_at.empty()}});
            }
            return http::json_response(200, wvalue{{"data", std::move(entries)}, {"unreadCount", feed.unread},
                {"pagination", wvalue{{"page", paging.page}, {"pageSize", paging.size}, {"total", feed.total}}}});
        });
    });
    CROW_ROUTE(app, "/api/notifications/unread-count")([&config, origin](const crow::request& req) {
        return http::service_request(config, origin, req, auth::Access::authenticated, [&](const auto& session) {
            http::check_query(req, {});
            notifications::evaluate_overdue(session.database, orders::format_timestamp(orders::clock_now()));
            return http::success(wvalue{{"unreadCount", notifications::unread_count(session.database, session.account.id)}});
        });
    });
    CROW_ROUTE(app, "/api/notifications/<string>/read").methods(HTTPMethod::Post)(
        [&config, origin](const crow::request& req, std::string id) {
            return http::service_request(config, origin, req, auth::Access::authenticated, [&](const auto& session) {
                require_empty(req);
                if (!notifications::mark_read(session.database, session.account.id, http::resource_id(id))) {
                    throw http::RequestError{404, "NOT_FOUND", "The notification was not found."};
                }
                return http::safe_response(crow::response(204));
            });
        });
    CROW_ROUTE(app, "/api/notifications/read-all").methods(HTTPMethod::Post)(
        [&config, origin](const crow::request& req) {
            return http::service_request(config, origin, req, auth::Access::authenticated, [&](const auto& session) {
                require_empty(req);
                notifications::mark_all_read(session.database, session.account.id);
                return http::safe_response(crow::response(204));
            });
        });
    CROW_ROUTE(app, "/api/profile/notification-preferences").methods(HTTPMethod::Get, HTTPMethod::Patch)(
        [&config, origin](const crow::request& req) {
            return http::service_request(config, origin, req, auth::Access::authenticated, [&](const auto& session) {
                auto preferences = notifications::preferences(session.database, session.account.id);
                if (req.method == HTTPMethod::Patch) {
                    const auto body = http::json_object(req, {"restockAlerts", "inventoryAlerts"}, false);
                    if (body.size() == 0) http::invalid("", "Supply at least one optional preference.");
                    if (body.has("restockAlerts")) preferences.restock_alerts = boolean_field(body, "restockAlerts");
                    if (body.has("inventoryAlerts")) preferences.inventory_alerts = boolean_field(body, "inventoryAlerts");
                    notifications::set_preferences(session.database, session.account.id, preferences);
                }
                return http::success(prefs_json(preferences));
            });
        });
}

}
