#include "state.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string_view>

namespace booktimer {
using namespace std::chrono;

State::State()
    : books{
          {1, "The Geometry of Rain", "Mira Solano", "Mathematics / proofs", 34500, 8, {}},
          {2, "Atlas of Quiet Systems", "Lea Vergel", "Computer science / systems", 39500, 6, {}},
          {3, "Notes from the Lantern Lab", "Emil Pascual", "Physics / experiments", 28000, 0, demo_today + days{2}},
          {4, "A Field Guide to Small Ideas", "Lina Cortez", "Research / writing", 32000, 0, {}},
          {5, "Paper Cities", "Nico Estrella", "Architecture / urban studies", 45000, 3, {}},
          {6, "Between Two Semesters", "Ana Robles", "Literature / essays", 22500, 11, {}},
          {7, "The Listening Circuit", "Dara Lim", "Engineering / electronics", 36500, 5, {}},
          {8, "Borrowed Constellations", "Ramon Silang", "Astronomy / observation", 31000, 2, {}},
          {9, "The Margin Reader", "Sofia Reyes", "Literature / reading", 24500, 7, {}},
          {10, "Counting Fireflies", "Andres Flores", "Statistics / sample design", 33000, 4, {}},
          {11, "Maps of the Unwritten", "Bea Navarro", "Research / field notes", 38500, 6, {}},
          {12, "An Index of Echoes", "Marco Dizon", "Media / communication", 26500, 3, {}},
      },
      orders{
          {107, 2, books[1].title, 1, books[1].price, Status::pending, {}, {}},
          {106, 5, books[4].title, 1, books[4].price, Status::confirmed, {}, {}},
          {105, 6, books[5].title, 2, books[5].price, Status::ready,
           Pickup{demo_today + days{1}, "15:30", "West reading room"}, {}},
          {104, 1, books[0].title, 1, books[0].price, Status::completed,
           Pickup{demo_today - days{2}, "11:00", "West reading room"}, {}},
          {103, 7, books[6].title, 1, books[6].price, Status::cancelled, {}, "Cancelled by student."},
          {102, 8, books[7].title, 1, books[7].price, Status::rejected, {}, "Provider could not fill the request."},
          {101, 9, books[8].title, 1, books[8].price, Status::completed, {}, {}},
      } {}

const Book* State::book(int id) const {
    const auto match = std::ranges::find(books, id, &Book::id);
    return match == books.end() ? nullptr : &*match;
}

const Order* State::order(int id) const {
    const auto match = std::ranges::find(orders, id, &Order::id);
    return match == orders.end() ? nullptr : &*match;
}

bool has_reservation(Status status) {
    return status == Status::confirmed || status == Status::ready;
}

bool active(Status status) {
    return status == Status::pending || has_reservation(status);
}

int State::reserved(int book_id) const {
    int copies = 0;
    for (const auto& order : orders) {
        if (order.book_id == book_id && has_reservation(order.status)) copies += order.quantity;
    }
    return copies;
}

int State::available(const Book& item) const {
    return item.stock - reserved(item.id);
}

void State::save_plan(Plan plan) {
    const auto match = std::ranges::find(plans, plan.book_id, &Plan::book_id);
    if (match == plans.end()) plans.push_back(plan);
    else *match = plan;
}

std::string State::place_order(int book_id, int copies) {
    const auto* item = book(book_id);
    if (!item || copies < 1 || copies > available(*item)) return "That quantity is no longer available.";
    student_order = orders.empty() ? 101 : orders.front().id + 1;
    orders.insert(orders.begin(), {student_order, book_id, item->title, copies, item->price, Status::pending, {}, {}});
    return {};
}

std::string State::adjust_stock(int book_id, int change) {
    const auto item = std::ranges::find(books, book_id, &Book::id);
    if (item == books.end()) return "Choose a title first.";
    if (item->stock + change < reserved(book_id)) return "Stock cannot go below reserved copies.";
    if (item->stock + change > 999) return "The demo limit is 999 copies.";
    item->stock += change;
    return {};
}

namespace {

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

bool blank(const std::string& text) {
    return text.find_first_not_of(" \t\r\n") == std::string::npos;
}

std::string fold(std::string text) {
    for (char& ch : text) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    return text;
}

}

std::string State::create_book() {
    if (blank(add_book.title) || blank(add_book.author)) return "Enter a title and author.";
    const auto price = parse_price(add_book.price);
    if (!price) return "Enter a PHP price such as 295.50.";
    const auto stock = whole_number(add_book.stock, 999);
    if (!stock) return "Enter 0 to 999 copies.";
    inventory_book = books.empty() ? 1 : books.back().id + 1;
    books.push_back({inventory_book, add_book.title, add_book.author, "Provider submission", *price, *stock, {}});
    inventory_search.clear();
    add_book = {};
    return {};
}

std::string State::change_order(int id, Status next) {
    const auto match = std::ranges::find(orders, id, &Order::id);
    if (match == orders.end()) return "Choose an order first.";
    auto& order = *match;
    const auto item = std::ranges::find(books, order.book_id, &Book::id);
    switch (next) {
        case Status::confirmed:
            if (order.status != Status::pending) return "Only pending orders can be confirmed.";
            if (item == books.end() || available(*item) < order.quantity) return "There are not enough available copies.";
            break;
        case Status::rejected:
            if (order.status != Status::pending) return "Only pending orders can be rejected.";
            order.note = "Declined by the demo provider.";
            break;
        case Status::cancelled:
            if (order.status != Status::pending && order.status != Status::confirmed) return "This order can no longer be cancelled.";
            order.note = "Cancelled by the demo student.";
            break;
        case Status::ready:
            if (order.status != Status::confirmed || !order.pickup) return "Confirm the order and assign a pickup first.";
            break;
        case Status::completed:
            if (order.status != Status::ready || item == books.end()) return "Only ready orders can be completed.";
            item->stock -= order.quantity;
            break;
        case Status::pending:
            return "An existing order cannot be reset to pending.";
    }
    order.status = next;
    return {};
}

std::string State::schedule_pickup(int id) {
    const auto match = std::ranges::find(orders, id, &Order::id);
    if (match == orders.end() || !has_reservation(match->status)) return "Select a confirmed or ready order.";
    const auto date = parse_date(pickup.date);
    if (!date || *date < demo_today) return "Use a date on or after " + iso_date(demo_today) + ".";
    const std::string_view time = pickup.time;
    if (time.size() != 5 || time[2] != ':' || !whole_number(time.substr(0, 2), 23) ||
        !whole_number(time.substr(3, 2), 59)) return "Enter a 24-hour time as HH:MM.";
    if (blank(pickup.location)) return "Enter a pickup location.";
    match->pickup = Pickup{*date, pickup.time, pickup.location};
    return {};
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

std::string order_ref(int id) {
    return "BT-" + std::to_string(id);
}

std::string price_label(std::int64_t centavos) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "PHP %lld.%02d",
                  static_cast<long long>(centavos / 100), static_cast<int>(centavos % 100));
    return buffer;
}

bool matches(const Book& book, const std::string& query) {
    return fold(book.title + " " + book.author + " " + book.subject).find(fold(query)) != std::string::npos;
}

}
