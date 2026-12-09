#include "state.hpp"

#include <chrono>
#include <cstdlib>
#include <iostream>

namespace {

void require(bool condition, const char* name) {
    if (condition) return;
    std::cerr << name << '\n';
    std::exit(1);
}

}

int main() {
    using namespace booktimer;
    using std::chrono::days;

    require(parse_date("2028-02-29").has_value() && !parse_date("2026-02-29"), "leap-day validation");
    require(!parse_date("2026-12-1") && !whole_number("-0", 365), "strict text validation");
    const auto planned = preview(demo_today + days{12}, 7, 2, demo_today, 3, {});
    require(planned.adjusted == demo_today + days{14} && planned.latest == demo_today + days{7} &&
            planned.slack == 7 && planned.advice == Advice::buy_by, "extension and buy-by");
    require(preview(demo_today + days{7}, 7, 0, demo_today, 3, {}).advice == Advice::buy_now, "zero slack");
    require(preview(demo_today, 2, 0, demo_today, 1, {}).slack == -2, "negative slack");
    const auto cutoff = demo_today + days{4};
    require(preview(cutoff, 0, 0, demo_today, 0, cutoff).advice == Advice::wait_for_restock, "restock on cutoff");
    require(preview(cutoff, 0, 0, demo_today, 0, cutoff + days{1}).advice == Advice::use_alternative, "late restock");
    require(preview(cutoff, 0, 0, demo_today, 0, demo_today - days{1}).advice == Advice::use_alternative, "stale restock");

    State state;
    state.add_book = {"Maximum price", "Demo author", "99999.99", "999"};
    require(state.create_book().empty(), "book creation");
    const int book_id = state.inventory_book;
    require(state.place_order(book_id, 999).empty(), "place order at quantity limit");
    const int order_id = state.student_order;
    const auto& placed = *state.order(order_id);
    require(price_label(std::int64_t{placed.quantity} * placed.unit_price) == "PHP 99899990.01", "64-bit total");
    require(state.available(*state.book(book_id)) == 999, "pending copies are available");
    require(state.change_order(order_id, Status::confirmed).empty() &&
            state.available(*state.book(book_id)) == 0, "confirmation reserves copies");
    require(!state.adjust_stock(book_id, -1).empty(), "stock cannot drop below its reservation");
    require(state.change_order(order_id, Status::cancelled).empty() &&
            state.available(*state.book(book_id)) == 999, "cancellation releases copies");
    require(state.order(order_id)->status == Status::cancelled, "cancelled order stays in history");

    require(state.place_order(book_id, 2).empty(), "second order");
    const int pickup_id = state.student_order;
    require(state.change_order(pickup_id, Status::confirmed).empty(), "second confirmation");
    require(!state.change_order(pickup_id, Status::ready).empty(), "ready requires pickup");
    state.pickup = {iso_date(demo_today), "09:30", "Fictional desk"};
    require(state.schedule_pickup(pickup_id).empty() && state.change_order(pickup_id, Status::ready).empty() &&
            state.change_order(pickup_id, Status::completed).empty(), "pickup workflow");
    require(state.reserved(book_id) == 0 && state.book(book_id)->stock == 997 &&
            !state.change_order(pickup_id, Status::completed).empty(), "completion consumes exactly once");
}
