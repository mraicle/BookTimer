#include "http/order_routes.hpp"
#include "auth/security.hpp"
#include "catalog/books.hpp"
#include "config.hpp"
#include "http/request_support.hpp"
#include "management/management.hpp"
#include "orders/orders.hpp"

#include <algorithm>
#include <limits>
#include <set>

namespace booktimer {
namespace {

using namespace orders;
using crow::HTTPMethod;
using crow::json::rvalue;
using crow::json::type;
using crow::json::wvalue;
using http::invalid;
using http::RequestError;
using http::SessionRequest;

wvalue nullable(const std::string& value) {
    return value.empty() ? wvalue(nullptr) : wvalue(value);
}

wvalue::list lines_json(const std::vector<Line>& lines) {
    wvalue::list results;
    for (const auto& line : lines) {
        wvalue entry{{"bookId", line.book_id}, {"quantity", line.quantity}, {"unitPriceCentavos", line.unit_price},
                     {"lineTotalCentavos", line.subtotal}};
        if (line.available) {
            entry["title"] = line.title;
            entry["author"] = line.author;
            entry["available"] = *line.available;
        } else {
            entry["titleSnapshot"] = line.title;
            entry["authorSnapshot"] = line.author;
        }
        results.push_back(std::move(entry));
    }
    return results;
}

wvalue quote_json(const Quote& quote) {
    return wvalue{{"items", lines_json(quote.lines)}, {"totalCentavos", quote.total}, {"paymentMethod", "PAY_ON_PICKUP"}};
}

crow::response failure(const OrderError& issue) {
    wvalue problem{{"code", issue.code}, {"message", issue.message}, {"fields", wvalue::object{}}};
    if (issue.book_id) problem["bookId"] = issue.book_id;
    if (issue.updated_quote) problem["quote"] = quote_json(*issue.updated_quote);
    return http::json_response(issue.status, wvalue{{"error", std::move(problem)}});
}

wvalue pickup_json(const Pickup& pickup) {
    wvalue result{{"scheduledAt", pickup.scheduled_at}, {"location", pickup.location},
                  {"instructions", nullable(pickup.instructions)}, {"timeZone", "Asia/Manila"}};
    if (const auto time = parse_timestamp(pickup.scheduled_at)) {
        const auto local = format_timestamp(*time + scheduler::manila_utc_offset);
        result["localDate"] = local.substr(0, 10);
        result["localTime"] = local.substr(11, 8);
    } else {
        result["localDate"] = nullptr;
        result["localTime"] = nullptr;
    }
    return result;
}

std::int64_t pickup_revision(const Database& db, std::int64_t order_id) {
    auto row = db.prepare("SELECT COALESCE(MAX(h.id),0) FROM order_history h "
                          "JOIN pickup_revisions r ON r.history_id=h.id WHERE h.order_id=?1;");
    row.bind(1, order_id);
    if (!row.step()) throw std::runtime_error("Could not read pickup revision");
    return row.integer(0);
}

wvalue order_json(const Database& db, const Order& order, bool management, Time now, bool detail = false) {
    wvalue result{{"id", order.id}, {"orderRef", order.reference}, {"status", status_name(order.status)},
                  {"totalCentavos", order.total}, {"amountPaidCentavos", order.amount_paid},
                  {"amountDueCentavos", order.payment_status == "UNPAID" ? order.total : 0},
                  {"paymentMethod", "PAY_ON_PICKUP"}, {"paymentStatus", order.payment_status},
                  {"createdAt", order.created_at}, {"updatedAt", order.updated_at}, {"completedAt", nullable(order.completed_at)},
                  {"paidAt", nullable(order.paid_at)}, {"cancellationOrRejectionReason", nullable(order.reason)},
                  {"items", lines_json(order_lines(db, order.id))},
                  {"canCancel", management ? active(order.status) :
                                           order.status == Status::pending || order.status == Status::confirmed}};
    if (management) result["student"] = wvalue{{"id", order.student_id}, {"studentId", order.student_number},
                                               {"fullName", order.student_name}};
    if (const auto pickup = current_pickup(db, order.id)) {
        auto schedule = pickup_json(*pickup);
        schedule["state"] = pickup_state(order, *pickup, now);
        result["pickup"] = std::move(schedule);
    } else {
        result["pickup"] = nullptr;
    }
    if (detail) {
        if (management) result["pickupRevision"] = pickup_revision(db, order.id);
        wvalue::list timeline;
        for (const auto& event : order_history(db, order.id)) {
            wvalue entry{{"eventType", event.event}, {"fromStatus", nullable(event.from)}, {"toStatus", nullable(event.to)},
                         {"reason", nullable(event.reason)}, {"createdAt", event.created_at}};
            if (management) entry["actorUserId"] = event.actor;
            if (event.pickup) entry["pickup"] = pickup_json(*event.pickup);
            if (event.previous_pickup) entry["previousPickup"] = pickup_json(*event.previous_pickup);
            timeline.push_back(std::move(entry));
        }
        result["history"] = std::move(timeline);
    }
    return result;
}

template <typename Handler>
crow::response order_request(const Config& config, const http::RequestOrigin& origin,
                             const crow::request& req, auth::Access access, Handler handler) {
    return http::checked_request(origin, req, [&] {
        try {
            const bool write = req.method != HTTPMethod::Get && req.method != HTTPMethod::Head;
            SessionRequest session(config, http::protected_token(origin, req, write), access, req);
            auto response = handler(session, clock_now());
            session.transaction.commit();
            return response;
        } catch (const OrderError& issue) {
            return failure(issue);
        }
    });
}

Order require_order(const SessionRequest& session, std::string_view id, bool management) {
    const auto number = http::positive_number(id, "id", std::numeric_limits<std::int64_t>::max());
    auto order = find_order(session.database, number, management ? 0 : session.account.id);
    if (!order) throw RequestError{404, "NOT_FOUND", "The order was not found."};
    return std::move(*order);
}

std::vector<Selection> selections(const rvalue& body, bool accepted_quote) {
    if (!body.has("items") || body["items"].t() != type::List) invalid("items", "Include an array of order items.");
    const auto& items = body["items"];
    if (items.size() == 0 || items.size() > max_lines) invalid("items", "Include between 1 and 50 different books.");
    std::vector<Selection> result;
    for (const auto& item : items) {
        if (item.t() != type::Object) invalid("items", "Each order item must be an object.");
        std::set<std::string> fields;
        for (const auto& key : item.keys()) {
            if (!fields.insert(key).second) throw RequestError{400, "BAD_REQUEST", "JSON fields must be unique."};
            if (key != "bookId" && key != "quantity" && !(accepted_quote && key == "expectedUnitPriceCentavos")) {
                invalid("items", "An order item contains an unsupported field.");
            }
        }
        auto book = http::integer_field(item, "bookId", std::numeric_limits<std::int64_t>::max());
        auto quantity = http::integer_field(item, "quantity", max_quantity);
        if (book < 1 || quantity < 1) invalid("items", "Book IDs and quantities must be positive.");
        auto price = accepted_quote ? http::integer_field(item, "expectedUnitPriceCentavos", catalog::max_price_centavos) : 0;
        result.push_back({book, quantity, price});
    }
    return result;
}

std::string idempotency_key(const rvalue& body) {
    if (!body.has("idempotencyKey") || body["idempotencyKey"].t() != type::String) {
        invalid("idempotencyKey", "Supply a client-generated submission key.");
    }
    const auto key = http::string_field(body, "idempotencyKey");
    const auto allowed = [](char ch) {
        return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '-' || ch == '_';
    };
    if (key.size() < 16 || key.size() > 128 || !std::all_of(key.begin(), key.end(), allowed)) {
        invalid("idempotencyKey", "Use 16 to 128 ASCII letters, digits, hyphens, or underscores.");
    }
    return key;
}

std::string validated_text(std::string_view input, const char* field, std::size_t limit, bool multiline = false) {
    auto value = auth::trim(input);
    if (value.empty()) return {};
    if (multiline) {
        for (std::size_t index = 0; (index = value.find("\r\n", index)) != std::string::npos;) value.erase(index, 1);
    }
    auto checked = value;
    if (multiline) std::replace(checked.begin(), checked.end(), '\n', ' ');
    if (!auth::valid_profile_text(checked, limit)) invalid(field, "Enter valid text within the field length limit.");
    return value;
}

std::string text_field(const rvalue& body, const char* field, std::size_t limit, bool multiline = false) {
    if (!body.has(field) || body[field].t() == type::Null) return {};
    if (body[field].t() != type::String) invalid(field, "Enter text for this field.");
    return validated_text(http::string_field(body, field), field, limit, multiline);
}

Status status_field(const rvalue& body, const char* field) {
    if (!body.has(field) || body[field].t() != type::String) invalid(field, "Supply a valid order status.");
    const auto value = parse_status(http::string_field(body, field));
    if (!value) invalid(field, "Supply a valid order status.");
    return *value;
}

std::optional<scheduler::Date> date_filter(const crow::request& req, const char* key) {
    const auto text = req.url_params.get(key);
    if (!text) return std::nullopt;
    if (std::string_view(text) < "1900-01-01" || std::string_view(text) > "2099-12-31") {
        invalid(key, "Use a Manila calendar date from 1900 through 2099.");
    }
    const auto date = scheduler::parse_date(text);
    if (!date) invalid(key, "Use a valid YYYY-MM-DD Manila calendar date.");
    return date;
}

std::int64_t paging_value(const crow::request& req, const char* key, std::int64_t fallback, std::int64_t max) {
    const auto value = req.url_params.get(key);
    return value ? http::positive_number(value, key, max) : fallback;
}

Filter list_filter(const crow::request& req, std::int64_t student, bool pickups, Time now) {
    Filter filter;
    filter.student_id = student;
    if (pickups) {
        filter.pickup_state = "upcoming";
        filter.now = format_timestamp(now).substr(0, 19);
    }
    const auto question = req.raw_url.find('?');
    if (question == std::string::npos || question + 1 == req.raw_url.size()) return filter;
    http::validate_query_encoding(std::string_view(req.raw_url).substr(question + 1));
    std::set<std::string> seen;
    for (const auto& key : req.url_params.keys()) {
        if (!seen.insert(key).second || (key != "page" && key != "pageSize" && key != "status" &&
            key != "from" && key != "to" && !(key == "q" && student == 0 && !pickups))) {
            invalid("", "Use supported query parameters, each at most once.");
        }
    }
    if (const auto text = req.url_params.get("status")) {
        const std::string_view status(text);
        if (pickups) {
            if (status != "upcoming" && status != "overdue" && status != "all") invalid("status", "Choose a pickup state.");
            filter.pickup_state = status;
        } else if (status == "ACTIVE") {
            filter.active_only = true;
        } else if (status != "ALL") {
            filter.status = parse_status(status);
            if (!filter.status) invalid("status", "Choose an order status.");
        }
    }
    if (const auto q = req.url_params.get("q")) filter.query = validated_text(q, "q", 150);
    const auto from = date_filter(req, "from");
    const auto to = date_filter(req, "to");
    if (from && to && *from > *to) invalid("to", "The end date must be on or after the start date.");
    if (from) filter.from = format_timestamp(manila_midnight(*from)).substr(0, 19);
    if (to) filter.until = format_timestamp(manila_midnight(*to + std::chrono::days{1})).substr(0, 19);
    filter.limit = paging_value(req, "pageSize", 20, 100);
    const auto page = paging_value(req, "page", 1, std::numeric_limits<std::int64_t>::max() / filter.limit);
    filter.offset = (page - 1) * filter.limit;
    return filter;
}

crow::response list_response(const SessionRequest& session, const Filter& filter, Time now) {
    const auto page = list_orders(session.database, filter);
    wvalue::list results;
    const bool management = auth::permits(session.account, auth::Access::management);
    for (const auto& order : page.orders) results.push_back(order_json(session.database, order, management, now));
    return http::json_response(200, wvalue{{"data", std::move(results)},
        {"pagination", wvalue{{"page", filter.offset / filter.limit + 1}, {"pageSize", filter.limit}, {"total", page.total}}}});
}

}

void add_order_routes(crow::SimpleApp& app, const Config& config) {
    const http::RequestOrigin origin(config.port);
    CROW_ROUTE(app, "/api/orders/quote").methods(HTTPMethod::Post)([&config, origin](const crow::request& req) {
        return order_request(config, origin, req, auth::Access::student, [&](const SessionRequest& session, Time) {
            const auto body = http::json_object(req, {"items"}, false);
            return http::success(quote_json(quote_order(session.database, selections(body, false))));
        });
    });
    CROW_ROUTE(app, "/api/orders").methods(HTTPMethod::Post)([&config, origin](const crow::request& req) {
        return order_request(config, origin, req, auth::Access::student, [&](const SessionRequest& session, Time now) {
            const auto body = http::json_object(req, {"items", "idempotencyKey"}, false);
            const auto submission = submit_order(session.database, session.account.id, idempotency_key(body), selections(body, true));
            auto response = http::success(order_json(session.database, submission.order, false, now, true),
                                          submission.replayed ? 200 : 201);
            response.set_header("Location", "/api/orders/" + std::to_string(submission.order.id));
            return response;
        });
    });
    CROW_ROUTE(app, "/api/orders")([&config, origin](const crow::request& req) {
        return order_request(config, origin, req, auth::Access::student, [&](const SessionRequest& session, Time now) {
            return list_response(session, list_filter(req, session.account.id, false, now), now);
        });
    });
    CROW_ROUTE(app, "/api/orders/<string>")([&config, origin](const crow::request& req, std::string id) {
        return order_request(config, origin, req, auth::Access::authenticated, [&](const SessionRequest& session, Time now) {
            const bool management = auth::permits(session.account, auth::Access::management);
            const auto order = require_order(session, id, management);
            return http::success(order_json(session.database, order, management, now, true));
        });
    });
    CROW_ROUTE(app, "/api/orders/<string>/cancel").methods(HTTPMethod::Post)(
        [&config, origin](const crow::request& req, std::string id) {
            return order_request(config, origin, req, auth::Access::student, [&](const SessionRequest& session, Time now) {
                const auto order = require_order(session, id, false);
                const auto reason = req.body.empty() ? std::string{} :
                    text_field(http::json_object(req, {"reason"}, false), "reason", 400, true);
                const auto updated = transition_order(session.database, order, session.account.id, false,
                                                      order.status, Status::cancelled, reason);
                return http::success(order_json(session.database, updated, false, now, true));
            });
        });
    CROW_ROUTE(app, "/api/provider/orders")([&config, origin](const crow::request& req) {
        return order_request(config, origin, req, auth::Access::management, [&](const SessionRequest& session, Time now) {
            return list_response(session, list_filter(req, 0, false, now), now);
        });
    });
    CROW_ROUTE(app, "/api/provider/students/<string>/orders")([&config, origin](const crow::request& req, std::string id) {
        return order_request(config, origin, req, auth::Access::management, [&](const SessionRequest& session, Time now) {
            const auto student_id = http::positive_number(id, "id", std::numeric_limits<std::int64_t>::max());
            if (!management::find_student(session.database, student_id)) {
                throw RequestError{404, "NOT_FOUND", "The student account was not found."};
            }
            return list_response(session, list_filter(req, student_id, false, now), now);
        });
    });
    CROW_ROUTE(app, "/api/provider/orders/<string>/transition").methods(HTTPMethod::Post)(
        [&config, origin](const crow::request& req, std::string id) {
            return order_request(config, origin, req, auth::Access::management, [&](const SessionRequest& session, Time now) {
                const auto order = require_order(session, id, true);
                const auto body = http::json_object(req, {"expectedStatus", "targetStatus", "reason"}, false);
                const auto updated = transition_order(session.database, order, session.account.id, true,
                    status_field(body, "expectedStatus"), status_field(body, "targetStatus"), text_field(body, "reason", 400, true));
                return http::success(order_json(session.database, updated, true, now, true));
            });
        });
    CROW_ROUTE(app, "/api/provider/orders/<string>/pickup").methods(HTTPMethod::Put)(
        [&config, origin](const crow::request& req, std::string id) {
            return order_request(config, origin, req, auth::Access::management, [&](const SessionRequest& session, Time now) {
                const auto order = require_order(session, id, true);
                const auto body = http::json_object(req, {"scheduledAt", "location", "instructions", "expectedPickupRevision"}, false);
                if (body.has("expectedPickupRevision") && http::integer_field(body, "expectedPickupRevision",
                    std::numeric_limits<std::int64_t>::max()) != pickup_revision(session.database, order.id)) {
                    throw RequestError{409, "PICKUP_CHANGED", "The pickup schedule changed. Review the latest schedule before saving again."};
                }
                const auto timestamp = text_field(body, "scheduledAt", 20);
                const auto instant = parse_timestamp(timestamp);
                const auto first = manila_midnight(scheduler::parse_date("1900-01-01").value());
                const auto after_last = manila_midnight(scheduler::parse_date("2100-01-01").value());
                if (!instant || *instant < first || *instant >= after_last) {
                    invalid("scheduledAt", "Use YYYY-MM-DDTHH:MM:SSZ for a Manila date from 1900 through 2099.");
                }
                const auto location = text_field(body, "location", 160);
                if (location.empty()) invalid("location", "Enter a pickup location.");
                assign_pickup(session.database, order, session.account.id,
                              {timestamp, location, text_field(body, "instructions", 400, true)}, now);
                return http::success(order_json(session.database, order, true, now, true));
            });
        });
    CROW_ROUTE(app, "/api/provider/pickups")([&config, origin](const crow::request& req) {
        return order_request(config, origin, req, auth::Access::management, [&](const SessionRequest& session, Time now) {
            return list_response(session, list_filter(req, 0, true, now), now);
        });
    });
}

const char* order_allowed_methods(std::string_view path) {
    if (path == "/api/orders") return "GET, HEAD, POST, OPTIONS";
    if (path == "/api/orders/quote" || (path.starts_with("/api/orders/") && path.ends_with("/cancel")) ||
        (path.starts_with("/api/provider/orders/") && path.ends_with("/transition"))) return "POST, OPTIONS";
    if (path.starts_with("/api/provider/orders/") && path.ends_with("/pickup")) return "PUT, OPTIONS";
    return nullptr;
}

}
