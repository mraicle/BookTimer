#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace booktimer::scheduler {

using Date = std::chrono::sys_days;
inline constexpr std::int64_t max_academic_days = 10'000;
inline constexpr std::chrono::hours manila_utc_offset{8};

std::optional<Date> parse_date(std::string_view text);
std::string format_date(Date date);
Date manila_date(std::chrono::system_clock::time_point instant);

enum class Action { buy_by, buy_now, wait_for_restock, use_alternative };
enum class Reason { stock_before_cutoff, stock_at_or_after_cutoff, restock_in_window, no_viable_restock, archived };

struct Inputs {
    Date original_deadline;
    std::int64_t confirmed_extension_days;
    std::int64_t study_days;
    Date reference_date;
    std::int64_t available_stock;
    std::optional<Date> restock_date;
    bool archived;
};

struct Recommendation {
    Date original_deadline;
    std::int64_t confirmed_extension_days;
    Date effective_deadline;
    std::int64_t study_days;
    Date reference_date;
    Date latest_buy;
    std::int64_t slack_days;
    Action action;
    Reason reason;
    bool insufficient_study_time;
    bool uses_restock_estimate;
};

// Empty when an input or a derived date is outside the supported range.
std::optional<Recommendation> calculate(const Inputs& input);

enum class OrderStatus { pending, confirmed, preparing, ready_for_pickup, completed, cancelled, rejected };

struct OrderForBook {
    std::int64_t student_id;
    std::int64_t book_id;
    OrderStatus status;
    std::optional<Date> pickup_date;
};

struct Fulfillment {
    bool has_pending_order = false;
    bool has_reserved_order = false;
    bool has_reservation_without_current_pickup = false;
    bool has_completed_order = false;
    std::optional<Date> earliest_pickup;
    bool late_pickup = false;
};

Fulfillment evaluate_pickups(std::int64_t student_id, std::int64_t book_id,
                             Date reference_date, Date latest_buy, std::span<const OrderForBook> orders);

}
