#include "http/management_routes.hpp"
#include "catalog/books.hpp"
#include "config.hpp"
#include "http/service_support.hpp"
#include "management/management.hpp"
#include "orders/orders.hpp"

#include <algorithm>

namespace booktimer {
namespace {

using crow::json::wvalue;

wvalue student_json(const management::Student& student) {
    return wvalue{{"id", student.id}, {"studentId", student.student_id}, {"fullName", student.name},
                  {"course", student.course}, {"yearLevel", student.year_level}, {"section", student.section}, {"active", student.active}};
}

scheduler::Date report_date(std::string_view value, const char* field, scheduler::Date fallback) {
    if (value.empty()) return fallback;
    const auto date = scheduler::parse_date(value);
    if (!date || value < "1900-01-01" || value > "2099-12-31") {
        http::invalid(field, "Use a valid Manila date from 1900 through 2099.");
    }
    return *date;
}

management::Range range(scheduler::Date start, scheduler::Date end) {
    return {orders::format_timestamp(orders::manila_midnight(start)).substr(0, 19),
            orders::format_timestamp(orders::manila_midnight(end + std::chrono::days{1})).substr(0, 19)};
}

wvalue period_json(const management::Period& period) {
    return wvalue{{"realizedRevenueCentavos", period.revenue}, {"paidOrders", period.paid_orders},
                  {"legacyPaidOrders", period.legacy_paid_orders}, {"newOrders", period.new_orders},
                  {"completedOrders", period.completed_orders}, {"cancelledOrders", period.cancelled_orders},
                  {"rejectedOrders", period.rejected_orders}};
}

wvalue current_json(const management::Current& current) {
    return wvalue{{"pendingOrders", current.pending_orders}, {"activeOrders", current.active_orders},
                  {"stockOnHand", current.physical}, {"reservedStock", current.reserved}, {"availableStock", current.available},
                  {"lowStockTitles", current.low_stock_titles}, {"outOfStockTitles", current.out_of_stock_titles},
                  {"upcomingPickups", current.upcoming_pickups}, {"overduePickups", current.overdue_pickups}};
}

wvalue::list alerts_json(const Database& db) {
    wvalue::list entries;
    for (const auto& alert : management::inventory_alerts(db)) {
        const auto available = alert.physical - alert.reserved;
        entries.emplace_back(wvalue{{"bookId", alert.id}, {"title", alert.title}, {"stockOnHand", alert.physical},
            {"reservedStock", alert.reserved}, {"available", available},
            {"stockStatus", available == 0 ? "out-of-stock" : "low-stock"}});
    }
    return entries;
}

}

void add_management_routes(crow::SimpleApp& app, const Config& config) {
    const http::RequestOrigin origin(config.port);
    CROW_ROUTE(app, "/api/provider/students")([&config, origin](const crow::request& req) {
        return http::service_request(config, origin, req, auth::Access::management, [&](const auto& session) {
            http::check_query(req, {"q", "course", "yearLevel", "page", "pageSize"});
            const auto paging = http::paginate(req);
            const auto students = management::list_students(session.database, http::query_text(req, "q", 150),
                http::query_text(req, "course", 120), http::query_text(req, "yearLevel", 32), paging.size, paging.offset());
            wvalue::list rows;
            for (const auto& student : students.entries) rows.push_back(student_json(student));
            return http::page_response(std::move(rows), paging, students.total);
        });
    });
    CROW_ROUTE(app, "/api/provider/students/<string>")([&config, origin](const crow::request& req, std::string id) {
        return http::service_request(config, origin, req, auth::Access::management, [&](const auto& session) {
            const auto student = management::find_student(session.database, http::resource_id(id));
            if (!student) throw http::RequestError{404, "NOT_FOUND", "The student account was not found."};
            return http::success(student_json(*student));
        });
    });
    CROW_ROUTE(app, "/api/provider/reports")([&config, origin](const crow::request& req) {
        return http::service_request(config, origin, req, auth::Access::management, [&](const auto& session) {
            http::check_query(req, {"from", "to", "page", "pageSize"});
            const auto paging = http::paginate(req);
            const auto now = orders::clock_now();
            const auto today = scheduler::manila_date(now);
            const auto end = report_date(http::query_value(req, "to"), "to", today);
            const auto first = scheduler::parse_date("1900-01-01").value();
            const auto start = report_date(http::query_value(req, "from"), "from", std::max(first, end - std::chrono::days{29}));
            if (start > end) http::invalid("to", "The end date must be on or after the start date.");
            const auto window = range(start, end);
            const auto popular = management::popular_books(session.database, window, paging.size, paging.offset());
            wvalue::list entries;
            for (const auto& book : popular.entries) {
                entries.emplace_back(wvalue{{"bookId", book.id}, {"title", book.title}, {"quantitySold", book.quantity},
                                            {"archived", book.archived}});
            }
            return http::success(wvalue{
                {"range", wvalue{{"from", scheduler::format_date(start)}, {"to", scheduler::format_date(end)}, {"timeZone", "Asia/Manila"}}},
                {"period", period_json(management::period_report(session.database, window))},
                {"current", current_json(management::current_report(session.database, orders::format_timestamp(now)))},
                {"inventoryAlerts", alerts_json(session.database)}, {"popularBooks", std::move(entries)},
                {"popularPagination", wvalue{{"page", paging.page}, {"pageSize", paging.size}, {"total", popular.total}}}});
        });
    });
    CROW_ROUTE(app, "/api/provider/dashboard")([&config, origin](const crow::request& req) {
        return http::service_request(config, origin, req, auth::Access::management, [&](const auto& session) {
            http::check_query(req, {});
            const auto now = orders::clock_now();
            const auto today = scheduler::manila_date(now);
            const auto current = management::current_report(session.database, orders::format_timestamp(now));
            const auto period = management::period_report(session.database, range(today, today));
            orders::Filter filter;
            filter.limit = 5;
            wvalue::list recent;
            for (const auto& order : orders::list_orders(session.database, filter).orders) {
                recent.emplace_back(wvalue{{"id", order.id}, {"orderRef", order.reference}, {"status", orders::status_name(order.status)},
                                           {"totalCentavos", order.total}, {"createdAt", order.created_at}});
            }
            return http::success(wvalue{{"manilaDate", scheduler::format_date(today)}, {"current", current_json(current)},
                {"today", period_json(period)}, {"recentOrders", std::move(recent)}, {"inventoryAlerts", alerts_json(session.database)}});
        });
    });
}

}
