#include "scheduler/schedule.hpp"

#include <array>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {

using namespace booktimer::scheduler;
using namespace std::chrono;

void expect(bool condition, const char* description) {
    if (!condition) throw std::runtime_error(description);
}

Date date(std::string_view text) {
    return parse_date(text).value();
}

void recommendations() {
    auto input = Inputs{date("2027-03-15"), 2, 5, date("2027-03-08"), 3, std::nullopt, false};
    auto result = calculate(input).value();
    expect(result.original_deadline == date("2027-03-15") && result.confirmed_extension_days == 2 &&
           result.study_days == 5 && result.reference_date == date("2027-03-08"), "Inputs are preserved");
    expect(result.effective_deadline == date("2027-03-17") && result.latest_buy == date("2027-03-12") &&
           result.slack_days == 4 && result.action == Action::buy_by && !result.insufficient_study_time, "Positive slack");
    input.confirmed_extension_days = 0;
    expect(calculate(input).value().latest_buy == date("2027-03-10"), "A possible extension is excluded from the confirmed total");
    input.confirmed_extension_days = 2;
    input.reference_date = date("2027-03-12");
    result = calculate(input).value();
    expect(result.slack_days == 0 && result.action == Action::buy_now && !result.insufficient_study_time, "Zero slack");
    input.reference_date += days{1};
    result = calculate(input).value();
    expect(result.slack_days == -1 && result.action == Action::buy_now && result.insufficient_study_time, "Negative slack");
    input.archived = true;
    result = calculate(input).value();
    expect(result.action == Action::use_alternative && result.reason == Reason::archived &&
           result.insufficient_study_time, "Archive overrides stock without hiding negative slack");
    input = {date("2027-03-12"), 0, 0, date("2027-03-12"), 1, std::nullopt, false};
    expect(calculate(input).value().action == Action::buy_now, "Deadline today with zero study days");
}

void restock_window() {
    auto input = Inputs{date("2027-03-17"), 0, 5, date("2027-03-08"), 0, std::nullopt, false};
    expect(calculate(input).value().action == Action::use_alternative, "Missing restock");
    for (auto text : {"2027-03-08", "2027-03-10", "2027-03-12"}) {
        input.restock_date = date(text);
        const auto result = calculate(input).value();
        expect(result.action == Action::wait_for_restock && result.uses_restock_estimate, "Restock within inclusive window");
    }
    for (auto text : {"2027-03-07", "2027-03-13"}) {
        input.restock_date = date(text);
        const auto result = calculate(input).value();
        expect(result.action == Action::use_alternative && !result.uses_restock_estimate, "Restock outside window");
    }
    input.restock_date = input.reference_date;
    input.archived = true;
    expect(calculate(input).value().action == Action::use_alternative, "Archived restock cannot offer a new purchase");
    input.archived = false;
    input.reference_date = date("2027-03-18");
    const auto result = calculate(input).value();
    expect(result.action == Action::use_alternative && result.insufficient_study_time, "No stock and overdue");
}

void calendar() {
    for (auto text : {"1900-02-29", "2027-02-29", "2028-04-31", "2028-13-01", "2028-01-00", "0000-01-01",
                      "10000-01-01", "2028-2-01", "2028-02-01T00:00:00", "+028-02-01", "2028-02-01 "}) {
        expect(!parse_date(text), "Invalid date accepted");
    }
    expect(format_date(date("0001-01-01")) == "0001-01-01" && format_date(date("9999-12-31")) == "9999-12-31",
           "Date formatting preserves supported endpoints");
    expect(parse_date("2000-02-29").has_value(), "Century leap year");
    auto input = Inputs{date("2028-02-28"), 2, 1, date("2028-02-27"), 1, std::nullopt, false};
    auto result = calculate(input).value();
    expect(result.effective_deadline == date("2028-03-01") && result.latest_buy == date("2028-02-29") &&
           result.slack_days == 2, "Leap and month boundaries");
    input = {date("2027-12-31"), 1, 2, date("2027-12-28"), 1, std::nullopt, false};
    result = calculate(input).value();
    expect(result.effective_deadline == date("2028-01-01") && result.latest_buy == date("2027-12-30"),
           "Year boundary in both directions");
    input = {date("2027-01-01"), max_academic_days, max_academic_days, date("2027-01-01"), 1, std::nullopt, false};
    expect(calculate(input).value().slack_days == 0, "Largest allowed day counts");
    input.study_days = std::numeric_limits<std::int64_t>::max();
    expect(!calculate(input), "Oversized study interval rejected");
    input.study_days = -1;
    expect(!calculate(input), "Negative study interval rejected");
    input.study_days = 0;
    input.confirmed_extension_days = -1;
    expect(!calculate(input), "Negative extension rejected");
    input.confirmed_extension_days = max_academic_days + 1;
    expect(!calculate(input), "Oversized extension rejected");
    input.confirmed_extension_days = 1;
    input.original_deadline = date("9999-12-31");
    expect(!calculate(input), "Derived deadline overflow rejected");
    input = {date("0001-01-01"), 0, 1, date("2027-01-01"), 1, std::nullopt, false};
    expect(!calculate(input), "Derived latest buy underflow rejected");
    input.study_days = 0;
    input.reference_date = Date::max();
    expect(!calculate(input), "Unsupported reference date rejected");
    input.reference_date = date("2027-01-01");
    input.available_stock = -1;
    expect(!calculate(input), "Negative available stock rejected");

    const auto midnight_manila = sys_seconds{date("2027-12-31")} + hours{16};
    expect(manila_date(midnight_manila - seconds{1}) == date("2027-12-31") &&
           manila_date(midnight_manila) == date("2028-01-01") &&
           manila_date(midnight_manila + hours{1}) == date("2028-01-01"), "Manila midnight and year rollover");
}

void pickups() {
    const auto today = date("2027-03-08");
    const auto cutoff = date("2027-03-12");
    const auto late = date("2027-03-14");
    const auto early = date("2027-03-11");
    std::array orders = {
        OrderForBook{1, 2, OrderStatus::pending, early},
        OrderForBook{1, 2, OrderStatus::confirmed, std::nullopt},
        OrderForBook{1, 2, OrderStatus::completed, early},
        OrderForBook{1, 2, OrderStatus::cancelled, early},
        OrderForBook{1, 2, OrderStatus::rejected, early},
        OrderForBook{7, 2, OrderStatus::confirmed, early},
        OrderForBook{1, 3, OrderStatus::confirmed, early},
        OrderForBook{1, 2, OrderStatus::preparing, date("2027-03-07")}
    };
    auto result = evaluate_pickups(1, 2, today, cutoff, orders);
    expect(result.has_pending_order && result.has_reserved_order && result.has_reservation_without_current_pickup &&
           result.has_completed_order && !result.earliest_pickup && !result.late_pickup,
           "Only current, scheduled reservations of the student and book count as pickup candidates");
    orders[1].pickup_date = late;
    result = evaluate_pickups(1, 2, today, cutoff, orders);
    expect(result.earliest_pickup == late && result.late_pickup &&
           result.has_reservation_without_current_pickup, "A late scheduled pickup can coexist with unknown pickups");
    orders[7] = {1, 2, OrderStatus::ready_for_pickup, cutoff};
    result = evaluate_pickups(1, 2, today, cutoff, orders);
    expect(result.earliest_pickup == cutoff && !result.late_pickup, "A pickup on the latest buy date is timely");
    orders[7].pickup_date = today;
    expect(evaluate_pickups(1, 2, today, cutoff, orders).earliest_pickup == today, "A pickup today is still viable");
    const std::array ignored{orders[2], orders[3], orders[4], orders[5], orders[6]};
    result = evaluate_pickups(1, 2, today, cutoff, ignored);
    expect(!result.has_pending_order && !result.has_reserved_order && !result.earliest_pickup &&
           result.has_completed_order && !result.late_pickup, "Terminal orders have no outstanding pickups");
}

}

int main() {
    try {
        recommendations();
        restock_window();
        calendar();
        pickups();
        std::cout << "Scheduler recommendation, calendar, range and pickup tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
