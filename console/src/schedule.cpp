#include "schedule.hpp"

#include <array>
#include <charconv>
#include <cstdio>

namespace booktimer {
using namespace std::chrono;

Date manila_date(system_clock::time_point instant) {
    return floor<days>(instant + hours{8});
}

std::optional<int> whole_number(std::string_view text, int maximum) {
    if (text.empty() || text.front() < '0' || text.front() > '9') return {};
    int value = 0;
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end || value < 0 || value > maximum) return {};
    return value;
}

std::optional<Date> parse_date(std::string_view text) {
    if (text.size() != 10 || text[4] != '-' || text[7] != '-') return {};
    const auto yyyy = whole_number(text.substr(0, 4), 2099);
    const auto mm = whole_number(text.substr(5, 2), 12);
    const auto dd = whole_number(text.substr(8, 2), 31);
    if (!yyyy || *yyyy < 1900 || !mm || !dd) return {};
    const year_month_day date = year{*yyyy}/unsigned(*mm)/unsigned(*dd);
    if (!date.ok()) return {};
    return Date{date};
}

std::string iso_date(Date date) {
    const year_month_day parts{date};
    char buffer[24];
    std::snprintf(buffer, sizeof(buffer), "%04d-%02u-%02u",
                  int(parts.year()), unsigned(parts.month()), unsigned(parts.day()));
    return buffer;
}

std::string month_name(Date date) {
    constexpr std::array names{"January", "February", "March", "April", "May", "June",
                               "July", "August", "September", "October", "November", "December"};
    return names[unsigned(year_month_day{date}.month()) - 1];
}

std::string short_date(Date date) {
    return month_name(date).substr(0, 3) + " " + std::to_string(unsigned(year_month_day{date}.day()));
}

Preview preview(Date deadline, int study_days, int extension_days, Date reference,
                int available, std::optional<Date> restock) {
    const Date adjusted = deadline + days{extension_days};
    const Date latest = adjusted - days{study_days};
    const int slack = static_cast<int>((latest - reference).count());
    Advice advice = Advice::use_alternative;
    if (available > 0) {
        advice = slack > 0 ? Advice::buy_by : Advice::buy_now;
    } else if (restock && *restock >= reference && *restock <= latest) {
        advice = Advice::wait_for_restock;
    }
    return {adjusted, latest, slack, advice};
}

}
