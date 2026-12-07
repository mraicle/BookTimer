#include "http/study_plan_routes.hpp"
#include "auth/security.hpp"
#include "catalog/books.hpp"
#include "config.hpp"
#include "http/request_support.hpp"
#include "orders/orders.hpp"
#include "scheduler/schedule.hpp"
#include "scheduler/study_plans.hpp"

#include <limits>

namespace booktimer {
namespace {

using crow::HTTPMethod;
using crow::json::rvalue;
using crow::json::type;
using crow::json::wvalue;
using http::invalid;
using http::RequestError;
using http::RequestOrigin;
using http::SessionRequest;

struct Pagination {
    std::int64_t page = 1;
    std::int64_t size = 20;
};

Pagination pagination(const crow::request& req) {
    Pagination result;
    const auto question = req.raw_url.find('?');
    if (question == std::string::npos || question + 1 == req.raw_url.size()) return result;
    http::validate_query_encoding(std::string_view(req.raw_url).substr(question + 1));
    bool seen_page = false;
    bool seen_size = false;
    for (const auto& key : req.url_params.keys()) {
        if (key == "page" && !seen_page) seen_page = true;
        else if (key == "pageSize" && !seen_size) seen_size = true;
        else invalid("", "Use only page and pageSize, each at most once.");
    }
    if (const auto size = req.url_params.get("pageSize")) result.size = http::positive_number(size, "pageSize", 100);
    if (const auto page = req.url_params.get("page")) {
        result.page = http::positive_number(page, "page",
                                            std::numeric_limits<std::int64_t>::max() / result.size);
    }
    return result;
}

plans::Fields plan_fields(const rvalue& body, plans::Fields fields = {}) {
    if (body.has("deadlineDate")) {
        if (body["deadlineDate"].t() != type::String) invalid("deadlineDate", "Enter a YYYY-MM-DD calendar date.");
        fields.deadline_date = http::string_field(body, "deadlineDate");
        if (!scheduler::parse_date(fields.deadline_date) || fields.deadline_date < "1900-01-01" ||
            fields.deadline_date > "2099-12-31") {
            invalid("deadlineDate", "Enter a valid calendar date from 1900-01-01 through 2099-12-31.");
        }
    }
    if (body.has("studyDays")) fields.study_days = http::integer_field(body, "studyDays", scheduler::max_academic_days);
    if (body.has("confirmedExtensionDays")) {
        fields.confirmed_extension_days = http::integer_field(body, "confirmedExtensionDays", scheduler::max_academic_days);
    }
    if (body.has("extensionNote")) {
        const auto& note = body["extensionNote"];
        if (note.t() == type::Null) fields.extension_note.clear();
        else if (note.t() == type::String) fields.extension_note = auth::trim(http::string_field(body, "extensionNote"));
        else invalid("extensionNote", "Enter text or null.");
        if (!fields.extension_note.empty() && !auth::valid_profile_text(fields.extension_note, 240)) {
            invalid("extensionNote", "Enter at most 240 characters of valid text on one line.");
        }
    }
    return fields;
}

std::int64_t plan_id(std::string_view id) {
    return http::positive_number(id, "id", std::numeric_limits<std::int64_t>::max());
}

[[noreturn]] void plan_not_found() {
    throw RequestError{404, "NOT_FOUND", "The study plan was not found."};
}

plans::Plan own_plan(const SessionRequest& session, std::string_view id) {
    auto plan = plans::find(session.database, session.account.id, plan_id(id));
    if (!plan) plan_not_found();
    return std::move(*plan);
}

catalog::Book linked_book(const Database& db, std::int64_t book_id) {
    auto book = catalog::find_book(db, book_id);
    if (!book) throw std::runtime_error("Study plan book is missing");
    return std::move(*book);
}

const char* action_code(scheduler::Action action) {
    switch (action) {
        case scheduler::Action::buy_by: return "BUY_BY";
        case scheduler::Action::buy_now: return "BUY_NOW";
        case scheduler::Action::wait_for_restock: return "WAIT_FOR_RESTOCK";
        case scheduler::Action::use_alternative: return "USE_ALTERNATIVE";
    }
    throw std::logic_error("Unknown recommendation");
}

struct Explanation {
    const char* code;
    const char* message;
};

Explanation explain(scheduler::Reason reason) {
    switch (reason) {
        case scheduler::Reason::stock_before_cutoff:
            return {"STOCK_BEFORE_CUTOFF", "Copies are available. Buy by the latest buy date to keep your study time."};
        case scheduler::Reason::stock_at_or_after_cutoff:
            return {"STOCK_AT_OR_AFTER_CUTOFF", "Copies are available and your latest buy date is today or has passed."};
        case scheduler::Reason::restock_in_window:
            return {"RESTOCK_IN_WINDOW", "The expected restock falls within your purchase window."};
        case scheduler::Reason::no_viable_restock:
            return {"NO_VIABLE_RESTOCK", "No copies are available and there is no expected restock within your purchase window."};
        case scheduler::Reason::archived:
            return {"BOOK_ARCHIVED", "This title is archived. Use an alternative if you still need a copy."};
    }
    throw std::logic_error("Unknown recommendation reason");
}

wvalue recommendation_json(const SessionRequest& session, const plans::Plan& plan, const catalog::Book& book, orders::Time now) {
    const auto today = scheduler::manila_date(now);
    const auto deadline = scheduler::parse_date(plan.fields.deadline_date);
    if (!deadline) throw std::runtime_error("Stored study plan deadline is invalid");
    const auto restock = scheduler::parse_date(book.restock_date);
    const auto result = scheduler::calculate({*deadline, plan.fields.confirmed_extension_days, plan.fields.study_days,
                                             today, book.available(), restock, book.archived()});
    if (!result) throw std::runtime_error("Stored study plan inputs are outside the scheduling range");
    const auto explanation = explain(result->reason);
    wvalue::list warnings;
    if (result->insufficient_study_time) warnings.emplace_back("INSUFFICIENT_STUDY_TIME");
    if (result->uses_restock_estimate) warnings.emplace_back("RESTOCK_ESTIMATE");
    const auto existing = orders::study_plan_fulfillment(session.database, session.account.id, book.id, plan.created_at,
                                                        now, today, result->latest_buy);
    const auto& timing = existing.timing;
    if (timing.late_pickup) warnings.emplace_back("LATE_PICKUP");
    wvalue fulfillment{{"hasPendingOrder", timing.has_pending_order}, {"hasReservedOrder", timing.has_reserved_order},
                       {"hasUnscheduledReservation", existing.has_unscheduled_reservation},
                       {"hasOverdueReservation", existing.has_overdue_reservation},
                       {"earliestPickupDate", timing.earliest_pickup ? wvalue(scheduler::format_date(*timing.earliest_pickup)) : wvalue(nullptr)},
                       {"hasTimelyScheduledReservation", timing.earliest_pickup.has_value() && !timing.late_pickup},
                       {"latePickup", timing.late_pickup}, {"completedSincePlanCount", existing.completed_since_plan},
                       {"latestCompletedAt", existing.latest_completed_at.empty() ? wvalue(nullptr) : wvalue(existing.latest_completed_at)}};
    return wvalue{{"bookId", book.id}, {"originalDeadline", scheduler::format_date(result->original_deadline)},
                  {"confirmedExtensionDays", result->confirmed_extension_days},
                  {"effectiveDeadline", scheduler::format_date(result->effective_deadline)}, {"studyDays", result->study_days},
                  {"referenceDate", scheduler::format_date(result->reference_date)}, {"latestBuy", scheduler::format_date(result->latest_buy)},
                  {"slackDays", result->slack_days}, {"availableStock", book.available()},
                  {"restockDate", restock ? wvalue(book.restock_date) : wvalue(nullptr)},
                  {"action", action_code(result->action)}, {"reasonCode", explanation.code}, {"reason", explanation.message},
                  {"overdue", result->insufficient_study_time}, {"warnings", std::move(warnings)},
                  {"archived", book.archived()}, {"fulfillment", std::move(fulfillment)}};
}

wvalue plan_json(const SessionRequest& session, const plans::Plan& plan, const catalog::Book& book, orders::Time now) {
    auto recommendation = recommendation_json(session, plan, book, now);
    const auto cover = catalog::cover_url(book);
    return wvalue{{"id", plan.id}, {"bookId", plan.book_id}, {"deadlineDate", plan.fields.deadline_date},
                  {"studyDays", plan.fields.study_days}, {"confirmedExtensionDays", plan.fields.confirmed_extension_days},
                  {"extensionNote", plan.fields.extension_note.empty() ? wvalue(nullptr) : wvalue(plan.fields.extension_note)},
                  {"createdAt", plan.created_at}, {"updatedAt", plan.updated_at},
                  {"book", wvalue{{"id", book.id}, {"title", book.details.title}, {"author", book.details.author},
                                   {"available", book.available()}, {"stockStatus", book.stock_status()},
                                   {"archived", book.archived()}, {"coverUrl", cover.empty() ? wvalue(nullptr) : wvalue(cover)}}},
                  {"recommendation", std::move(recommendation)}};
}

template <typename Handler>
crow::response student_request(const Config& config, const RequestOrigin& origin, const crow::request& req, Handler handler) {
    return http::checked_request(origin, req, [&] {
        const bool write = req.method != HTTPMethod::Get && req.method != HTTPMethod::Head;
        SessionRequest session(config, http::protected_token(origin, req, write), auth::Access::student, req);
        auto response = handler(session);
        session.transaction.commit();
        return response;
    });
}

}

void add_study_plan_routes(crow::SimpleApp& app, const Config& config) {
    const RequestOrigin origin(config.port);
    CROW_ROUTE(app, "/api/study-plans")([&config, origin](const crow::request& req) {
        return student_request(config, origin, req, [&](const SessionRequest& session) {
            const auto paging = pagination(req);
            const auto page = plans::list(session.database, session.account.id, paging.size, (paging.page - 1) * paging.size);
            const auto now = orders::clock_now();
            wvalue::list result;
            for (const auto& plan : page.entries) {
                result.push_back(plan_json(session, plan, linked_book(session.database, plan.book_id), now));
            }
            return http::json_response(200, wvalue{{"data", std::move(result)},
                {"pagination", wvalue{{"page", paging.page}, {"pageSize", paging.size}, {"total", page.total}}}});
        });
    });
    CROW_ROUTE(app, "/api/study-plans").methods(HTTPMethod::Post)([&config, origin](const crow::request& req) {
        return student_request(config, origin, req, [&](const SessionRequest& session) {
            const auto body = http::json_object(req, {"bookId", "deadlineDate", "studyDays", "confirmedExtensionDays", "extensionNote"}, false);
            const auto id = http::integer_field(body, "bookId", std::numeric_limits<std::int64_t>::max());
            if (id == 0) invalid("bookId", "Enter a positive book ID.");
            if (!body.has("deadlineDate")) invalid("deadlineDate", "This field is required.");
            if (!body.has("studyDays")) invalid("studyDays", "This field is required.");
            const auto fields = plan_fields(body);
            const auto book = catalog::find_book(session.database, id);
            if (!book || book->archived()) throw RequestError{404, "NOT_FOUND", "The book was not found."};
            const auto plan = plans::create(session.database, session.account.id, id, fields);
            if (!plan) throw RequestError{409, "PLAN_EXISTS", "You already have a study plan for this book."};
            auto response = http::success(plan_json(session, *plan, *book, orders::clock_now()), 201);
            response.set_header("Location", "/api/study-plans/" + std::to_string(plan->id));
            return response;
        });
    });
    CROW_ROUTE(app, "/api/study-plans/<string>")([&config, origin](const crow::request& req, std::string id) {
        return student_request(config, origin, req, [&](const SessionRequest& session) {
            const auto plan = own_plan(session, id);
            return http::success(plan_json(session, plan, linked_book(session.database, plan.book_id), orders::clock_now()));
        });
    });
    CROW_ROUTE(app, "/api/study-plans/<string>/recommendation")([&config, origin](const crow::request& req, std::string id) {
        return student_request(config, origin, req, [&](const SessionRequest& session) {
            const auto plan = own_plan(session, id);
            return http::success(recommendation_json(session, plan, linked_book(session.database, plan.book_id), orders::clock_now()));
        });
    });
    CROW_ROUTE(app, "/api/study-plans/<string>").methods(HTTPMethod::Patch)(
        [&config, origin](const crow::request& req, std::string id) {
            return student_request(config, origin, req, [&](const SessionRequest& session) {
                const auto plan = own_plan(session, id);
                const auto body = http::json_object(req, {"deadlineDate", "studyDays", "confirmedExtensionDays", "extensionNote"}, false);
                if (body.size() == 0) invalid("", "Supply at least one editable field.");
                const auto fields = plan_fields(body, plan.fields);
                const auto updated = plans::update(session.database, session.account.id, plan.id, fields);
                if (!updated) plan_not_found();
                return http::success(plan_json(session, *updated, linked_book(session.database, plan.book_id), orders::clock_now()));
            });
        });
    CROW_ROUTE(app, "/api/study-plans/<string>").methods(HTTPMethod::Delete)(
        [&config, origin](const crow::request& req, std::string id) {
            return student_request(config, origin, req, [&](const SessionRequest& session) {
                if (!req.body.empty()) throw RequestError{400, "BAD_REQUEST", "This endpoint does not accept a body."};
                if (!plans::remove(session.database, session.account.id, plan_id(id))) plan_not_found();
                return http::safe_response(crow::response(204));
            });
        });
}

const char* study_plan_allowed_methods(std::string_view path) {
    if (path == "/api/study-plans") return "GET, HEAD, POST, OPTIONS";
    constexpr std::string_view prefix = "/api/study-plans/";
    if (!path.starts_with(prefix)) return nullptr;
    const auto child = path.substr(prefix.size());
    if (child.find('/') == std::string_view::npos) return "GET, HEAD, PATCH, DELETE, OPTIONS";
    return nullptr;
}

}
