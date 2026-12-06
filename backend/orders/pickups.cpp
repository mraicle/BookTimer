#include "orders/orders.hpp"

#include <charconv>
#include <cstdio>

namespace booktimer::orders {
namespace {

using namespace std::chrono;

}

Time clock_now() {
    return std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
}

std::optional<Time> parse_timestamp(std::string_view value) {
    if (value.size() != 20 || value[10] != 'T' || value[13] != ':' || value[16] != ':' || value[19] != 'Z') {
        return std::nullopt;
    }
    const auto date = scheduler::parse_date(value.substr(0, 10));
    if (!date) return std::nullopt;
    const auto time_part = [value](int offset) {
        unsigned number = 0;
        const auto start = value.data() + offset;
        const auto parsed = std::from_chars(start, start + 2, number);
        return parsed.ec == std::errc{} && parsed.ptr == start + 2 ? number : 100u;
    };
    const auto hour = time_part(11);
    const auto minute = time_part(14);
    const auto second = time_part(17);
    if (hour > 23 || minute > 59 || second > 59) return std::nullopt;
    return *date + hours{hour} + minutes{minute} + seconds{second};
}

std::string format_timestamp(Time time) {
    const auto date = floor<days>(time);
    const hh_mm_ss clock{time - date};
    char time_text[11];
    std::snprintf(time_text, sizeof(time_text), "T%02d:%02d:%02dZ", int(clock.hours().count()),
                  int(clock.minutes().count()), int(clock.seconds().count()));
    return scheduler::format_date(date) + time_text;
}

Time manila_midnight(scheduler::Date date) {
    return date - scheduler::manila_utc_offset;
}

std::string pickup_state(const Order& order, const Pickup& pickup, Time now) {
    if (!reserved(order.status)) return "INACTIVE";
    const auto time = parse_timestamp(pickup.scheduled_at);
    if (!time) return "UNKNOWN";
    return *time < now ? "OVERDUE" : "UPCOMING";
}

std::optional<Pickup> current_pickup(const Database& db, std::int64_t id) {
    auto row = db.prepare("SELECT scheduled_at,location,instructions FROM pickups WHERE order_id=?1;");
    row.bind(1, id);
    if (!row.step()) return std::nullopt;
    return Pickup{row.text(0), row.text(1), row.text(2)};
}

void assign_pickup(const Database& db, const Order& order, std::int64_t actor, const Pickup& pickup, Time now) {
    if (!reserved(order.status)) throw OrderError{409, "INVALID_TRANSITION", "Pickups require a confirmed active order."};
    const auto time = parse_timestamp(pickup.scheduled_at);
    if (!time || pickup.location.empty()) throw OrderError{422, "VALIDATION_ERROR", "Enter a complete pickup schedule."};
    if (*time < now) throw OrderError{422, "PICKUP_IN_PAST", "Choose a pickup time that has not passed."};
    const auto previous = current_pickup(db, order.id);
    if (previous && previous->scheduled_at == pickup.scheduled_at && previous->location == pickup.location &&
        previous->instructions == pickup.instructions) return;

    auto schedule = db.prepare("INSERT INTO pickups(order_id,scheduled_at,location,instructions,created_by,updated_by,created_at,updated_at) "
        "VALUES(?1,?2,?3,NULLIF(?4,''),?5,?5,strftime('%Y-%m-%dT%H:%M:%fZ','now'),strftime('%Y-%m-%dT%H:%M:%fZ','now')) "
        "ON CONFLICT(order_id) DO UPDATE SET scheduled_at=excluded.scheduled_at,location=excluded.location,"
        "instructions=excluded.instructions,updated_by=excluded.updated_by,updated_at=excluded.updated_at;");
    schedule.bind(1, order.id);
    schedule.bind(2, pickup.scheduled_at);
    schedule.bind(3, pickup.location);
    schedule.bind(4, pickup.instructions);
    schedule.bind(5, actor);
    schedule.step();

    const auto history = record_history(db, order.id, actor, previous ? "PICKUP_UPDATED" : "PICKUP_ASSIGNED");
    auto revision = db.prepare("INSERT INTO pickup_revisions(history_id,scheduled_at,location,instructions,"
        "previous_scheduled_at,previous_location,previous_instructions) "
        "VALUES(?1,?2,?3,NULLIF(?4,''),NULLIF(?5,''),NULLIF(?6,''),NULLIF(?7,''));");
    revision.bind(1, history);
    revision.bind(2, pickup.scheduled_at);
    revision.bind(3, pickup.location);
    revision.bind(4, pickup.instructions);
    revision.bind(5, previous ? previous->scheduled_at : "");
    revision.bind(6, previous ? previous->location : "");
    revision.bind(7, previous ? previous->instructions : "");
    revision.step();
}

FulfillmentContext study_plan_fulfillment(const Database& db, std::int64_t student, std::int64_t book,
                                         std::string_view plan_created_at, Time now,
                                         scheduler::Date today, scheduler::Date latest_buy) {
    auto rows = db.prepare("SELECT o.status,p.scheduled_at,o.completed_at FROM orders o "
        "JOIN order_items i ON i.order_id=o.id LEFT JOIN pickups p ON p.order_id=o.id "
        "WHERE o.student_id=?1 AND i.book_id=?2 AND (o.status IN ('PENDING','CONFIRMED','PREPARING','READY_FOR_PICKUP') "
        "OR (o.status='COMPLETED' AND julianday(o.completed_at)>=julianday(?3))) "
        "ORDER BY julianday(o.completed_at) DESC,o.id DESC;");
    rows.bind(1, student);
    rows.bind(2, book);
    rows.bind(3, plan_created_at);
    FulfillmentContext result;
    std::vector<scheduler::OrderForBook> related;
    while (rows.step()) {
        const auto status = parse_status(rows.text(0)).value();
        std::optional<scheduler::Date> pickup_date;
        if (reserved(status)) {
            const auto time = parse_timestamp(rows.text(1));
            if (!time) result.has_unscheduled_reservation = true;
            else if (*time < now) result.has_overdue_reservation = true;
            else pickup_date = std::chrono::floor<std::chrono::days>(*time + scheduler::manila_utc_offset);
        }
        if (status == Status::completed) {
            ++result.completed_since_plan;
            if (result.latest_completed_at.empty()) result.latest_completed_at = rows.text(2);
        }
        related.push_back({student, book, status, pickup_date});
    }
    result.timing = scheduler::evaluate_pickups(student, book, today, latest_buy, related);
    return result;
}

}
