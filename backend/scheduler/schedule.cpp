#include "scheduler/schedule.hpp"

#include <charconv>
#include <cstdio>
#include <stdexcept>

namespace booktimer::scheduler {
namespace {

using namespace std::chrono;
constexpr Date first_date = year{1}/January/1;
constexpr Date last_date = year{9999}/December/31;

bool supported_date(Date value) {
    return first_date <= value && value <= last_date;
}

}

std::optional<Date> parse_date(std::string_view text) {
    if (text.size() != 10 || text[4] != '-' || text[7] != '-') return std::nullopt;
    const auto component = [text](std::size_t offset, std::size_t length) {
        unsigned value = 0;
        const auto begin = text.data() + offset;
        const auto end = begin + length;
        const auto parsed = std::from_chars(begin, end, value);
        return parsed.ec == std::errc{} && parsed.ptr == end ? value : 0u;
    };
    const auto year_number = component(0, 4);
    const year_month_day value = year{static_cast<int>(year_number)}/component(5, 2)/component(8, 2);
    if (year_number == 0 || !value.ok()) return std::nullopt;
    return Date{value};
}

std::string format_date(Date date) {
    if (!supported_date(date)) throw std::out_of_range("Calendar date is outside YYYY-MM-DD range");
    const year_month_day value{date};
    char text[11];
    std::snprintf(text, sizeof(text), "%04d-%02u-%02u", int(value.year()), unsigned(value.month()), unsigned(value.day()));
    return text;
}

Date manila_date(system_clock::time_point instant) {
    // Manila currently uses UTC+08:00 year-round. This converts current instants, not historical timezone rules.
    return floor<days>(floor<hours>(instant) + manila_utc_offset);
}

std::optional<Recommendation> calculate(const Inputs& input) {
    if (!supported_date(input.original_deadline) || !supported_date(input.reference_date) ||
        (input.restock_date && !supported_date(*input.restock_date)) ||
        input.study_days < 0 || input.study_days > max_academic_days ||
        input.confirmed_extension_days < 0 || input.confirmed_extension_days > max_academic_days ||
        input.available_stock < 0) return std::nullopt;

    const Date effective_deadline = input.original_deadline + days{static_cast<days::rep>(input.confirmed_extension_days)};
    const Date latest_buy = effective_deadline - days{static_cast<days::rep>(input.study_days)};
    if (!supported_date(effective_deadline) || !supported_date(latest_buy)) return std::nullopt;
    const auto slack_days = (latest_buy - input.reference_date).count();

    Action action = Action::use_alternative;
    Reason reason = Reason::no_viable_restock;
    if (input.archived) {
        reason = Reason::archived;
    } else if (input.available_stock > 0) {
        action = slack_days > 0 ? Action::buy_by : Action::buy_now;
        reason = slack_days > 0 ? Reason::stock_before_cutoff : Reason::stock_at_or_after_cutoff;
    } else if (input.restock_date && input.reference_date <= *input.restock_date && *input.restock_date <= latest_buy) {
        action = Action::wait_for_restock;
        reason = Reason::restock_in_window;
    }
    return Recommendation{input.original_deadline, input.confirmed_extension_days, effective_deadline, input.study_days,
                          input.reference_date, latest_buy, slack_days, action, reason, slack_days < 0,
                          action == Action::wait_for_restock};
}

Fulfillment evaluate_pickups(std::int64_t student_id, std::int64_t book_id,
                             Date reference_date, Date latest_buy, std::span<const OrderForBook> orders) {
    Fulfillment result;
    for (const auto& order : orders) {
        if (order.student_id != student_id || order.book_id != book_id) continue;
        switch (order.status) {
            case OrderStatus::cancelled:
            case OrderStatus::rejected:
                break;
            case OrderStatus::completed:
                result.has_completed_order = true;
                break;
            case OrderStatus::pending:
                result.has_pending_order = true;
                break;
            case OrderStatus::confirmed:
            case OrderStatus::preparing:
            case OrderStatus::ready_for_pickup:
                result.has_reserved_order = true;
                if (!order.pickup_date || *order.pickup_date < reference_date) {
                    result.has_reservation_without_current_pickup = true;
                } else if (!result.earliest_pickup || *order.pickup_date < *result.earliest_pickup) {
                    result.earliest_pickup = order.pickup_date;
                }
                break;
        }
    }
    result.late_pickup = result.earliest_pickup && *result.earliest_pickup > latest_buy;
    return result;
}

}
