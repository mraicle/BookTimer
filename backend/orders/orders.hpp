#pragma once

#include "database/database.hpp"
#include "scheduler/schedule.hpp"

#include <vector>

namespace booktimer::orders {

using Status = scheduler::OrderStatus;
using Time = std::chrono::sys_seconds;

inline constexpr std::size_t max_lines = 50;
inline constexpr std::int64_t max_quantity = 100;

const char* status_name(Status status);
std::optional<Status> parse_status(std::string_view status);
bool reserved(Status status);
bool active(Status status);

struct Selection {
    std::int64_t book_id;
    std::int64_t quantity;
    std::int64_t expected_price = 0;
};

struct Line {
    std::int64_t book_id;
    std::int64_t quantity;
    std::int64_t unit_price;
    std::int64_t subtotal;
    std::string title;
    std::string author;
    std::optional<std::int64_t> available;
};

struct Quote {
    std::vector<Line> lines;
    std::int64_t total = 0;
};

struct OrderError {
    int status;
    const char* code;
    const char* message;
    std::int64_t book_id = 0;
    std::optional<Quote> updated_quote = std::nullopt;
};

struct Order {
    std::int64_t id;
    std::string reference;
    std::int64_t student_id;
    std::string student_name;
    std::string student_number;
    Status status;
    std::int64_t total;
    std::string payment_status;
    std::int64_t amount_paid;
    std::string created_at;
    std::string updated_at;
    std::string completed_at;
    std::string paid_at;
    std::string reason;
};

struct Filter {
    std::int64_t student_id = 0; // Zero is the management view.
    std::optional<Status> status;
    bool active_only = false;
    std::string query;
    std::string from;
    std::string until;
    std::string pickup_state;
    std::string now;
    std::int64_t limit = 20;
    std::int64_t offset = 0;
};

struct Page {
    std::vector<Order> orders;
    std::int64_t total;
};

struct Submission {
    Order order;
    bool replayed;
};

struct Pickup {
    std::string scheduled_at;
    std::string location;
    std::string instructions;
};

struct History {
    std::string event;
    std::int64_t actor;
    std::string from;
    std::string to;
    std::string reason;
    std::string created_at;
    std::optional<Pickup> pickup;
    std::optional<Pickup> previous_pickup;
};

std::optional<Order> find_order(const Database& db, std::int64_t id, std::int64_t student_id = 0);
Page list_orders(const Database& db, const Filter& filter);
std::vector<Line> order_lines(const Database& db, std::int64_t id);
std::vector<History> order_history(const Database& db, std::int64_t id);
std::optional<Pickup> current_pickup(const Database& db, std::int64_t id);
std::int64_t record_history(const Database& db, std::int64_t order, std::int64_t actor, std::string_view event,
                            std::string_view from = {}, std::string_view to = {}, std::string_view reason = {});

// Sessions hold one immediate transaction around each read or mutation.
Quote quote_order(const Database& db, const std::vector<Selection>& selections);
Submission submit_order(const Database& db, std::int64_t student, std::string_view key,
                        std::vector<Selection> selections);
Order transition_order(const Database& db, const Order& order, std::int64_t actor, bool management,
                       Status expected, Status target, std::string_view reason);
void assign_pickup(const Database& db, const Order& order, std::int64_t actor, const Pickup& pickup, Time now);

Time clock_now();
std::optional<Time> parse_timestamp(std::string_view value);
std::string format_timestamp(Time time);
Time manila_midnight(scheduler::Date date);
std::string pickup_state(const Order& order, const Pickup& pickup, Time now);

struct FulfillmentContext {
    scheduler::Fulfillment timing;
    bool has_unscheduled_reservation = false;
    bool has_overdue_reservation = false;
    std::int64_t completed_since_plan = 0;
    std::string latest_completed_at;
};

FulfillmentContext study_plan_fulfillment(const Database& db, std::int64_t student, std::int64_t book,
                                         std::string_view plan_created_at, Time now,
                                         scheduler::Date today, scheduler::Date latest_buy);

}
