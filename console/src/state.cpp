#include "state.hpp"

#include <algorithm>
#include <cstdio>

namespace booktimer {

const Book* State::book(int id) const {
    const auto match = std::ranges::lower_bound(books, id, std::ranges::less{}, &Book::id);
    return match == books.end() || match->id != id ? nullptr : &*match;
}

const Order* State::order(int id) const {
    const auto match = std::ranges::lower_bound(orders, id, std::ranges::greater{}, &Order::id);
    return match == orders.end() || match->id != id ? nullptr : &*match;
}

bool has_reservation(Status status) {
    return status == Status::confirmed || status == Status::ready;
}

bool active(Status status) {
    return status == Status::pending || has_reservation(status);
}

int State::available(const Book& book) const {
    return book.stock - book.reserved;
}

std::optional<int> parse_price(std::string_view text) {
    const auto point = text.find('.');
    const auto pesos = whole_number(text.substr(0, point), 99999);
    if (!pesos) return {};
    if (point == std::string_view::npos) return *pesos * 100;
    const auto fraction = text.substr(point + 1);
    const auto centavos = whole_number(fraction, 99);
    if (!centavos || fraction.size() > 2) return {};
    return *pesos * 100 + *centavos * (fraction.size() == 1 ? 10 : 1);
}

std::string status_name(Status status) {
    switch (status) {
        case Status::pending: return "Pending";
        case Status::confirmed: return "Confirmed";
        case Status::ready: return "Ready for pickup";
        case Status::completed: return "Completed";
        case Status::cancelled: return "Cancelled";
        case Status::rejected: return "Rejected";
    }
    return {};
}

std::string order_ref(int id) { return "BT-" + std::to_string(id); }

std::string price_label(std::int64_t centavos) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "PHP %lld.%02d",
                  static_cast<long long>(centavos / 100), static_cast<int>(centavos % 100));
    return buffer;
}

std::string edit_price(int cents) { return price_label(cents).substr(4); }

bool matches(const Book& book, const std::string& query) {
    const auto fold = [](std::string text) {
        for (char& ch : text) if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        return text;
    };
    return fold(book.title + " " + book.author + " " + book.subject).find(fold(query)) != std::string::npos;
}

std::optional<Date> late_pickup(const std::vector<Order>& orders, int book_id, Date today, Date latest) {
    std::optional<Date> earliest;
    for (const auto& order : orders) {
        if (order.book_id != book_id || !has_reservation(order.status) || !order.pickup || order.pickup->date < today)
            continue;
        if (!earliest || order.pickup->date < *earliest) earliest = order.pickup->date;
    }
    return earliest && *earliest > latest ? earliest : std::nullopt;
}

}
