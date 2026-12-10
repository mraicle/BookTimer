#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <string_view>

namespace booktimer {

using Date = std::chrono::sys_days;
inline constexpr Date demo_today = std::chrono::year{2026}/12/10;
inline constexpr Date last_input_date = std::chrono::year{2099}/12/31;
inline constexpr int max_plan_days = 365;

enum class Advice { buy_now, buy_by, wait_for_restock, use_alternative };

struct Preview {
    Date adjusted;
    Date latest;
    int slack;
    Advice advice;
};

std::optional<int> whole_number(std::string_view text, int maximum);
std::optional<Date> parse_date(std::string_view text);
std::string iso_date(Date date);
std::string short_date(Date date);
std::string month_name(Date date);
Date manila_date(std::chrono::system_clock::time_point instant);
Preview preview(Date deadline, int study_days, int extension_days, Date reference,
                int available, std::optional<Date> restock);

}
