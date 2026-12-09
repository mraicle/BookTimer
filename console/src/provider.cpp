#include "ui.hpp"

#include <algorithm>
#include <chrono>
#include <numeric>

namespace booktimer {
using namespace ftxui;

namespace {

Element heading(std::string section, std::string title) {
    return vbox({gap(), point(std::move(section), pale_rose), point(std::move(title), gold), gap()});
}

Element overview(Console& ui) {
    auto& state = ui.state;
    const auto pending = std::ranges::count(state.orders, Status::pending, &Order::status);
    const auto pickups = std::ranges::count_if(state.orders, [](const Order& order) {
        return has_reservation(order.status) && order.pickup.has_value();
    });
    const int available = std::accumulate(state.books.begin(), state.books.end(), 0,
        [&state](int total, const Book& book) { return total + state.available(book); });
    auto review = ui.button("overview-queue", "Review orders", [&ui] { ui.go(Page::provider_orders, "queue-filter"); }, true);
    auto manage = ui.button("overview-stock", "Open inventory", [&ui] { ui.go(Page::inventory, "inventory-search"); });
    auto orders = ui.counter("pending", "Pending", static_cast<int>(pending));
    auto copies = ui.counter("available", "Available", available);
    auto ready = ui.counter("pickups", "Pickups", static_cast<int>(pickups));
    auto summary = vbox({
        point("P R O V I D E R   D E S K", pale_rose), gap(),
        point("Keep the shelves moving.", gold), gap(),
        copy("Review requests, keep available counts accurate, and prepare books for pickup.", cream), gap(),
        hbox({std::move(review)}), std::move(manage), gap(2),
        hbox({std::move(orders), space(6), std::move(copies), space(6), std::move(ready)})
    });
    Elements watch{gap(), point("STOCK WATCH", muted), gap()};
    for (const auto& book : state.books) {
        if (state.available(book) == 0) watch.push_back(copy(book.title, pale_rose));
    }
    if (watch.size() == 3) watch.push_back(label("Every title has copies available.", sage));
    watch.push_back(gap());
    return vbox({gap(ui.short_window() ? 1 : 3),
                 ui.columns(std::move(summary), slab(vbox(std::move(watch)), rose), 55)});
}

Element inventory(Console& ui) {
    auto& state = ui.state;
    std::vector<int> results;
    for (const auto& book : state.books) if (matches(book, state.inventory_search)) results.push_back(book.id);
    if (std::ranges::find(results, state.inventory_book) == results.end() && !results.empty())
        state.inventory_book = results.front();
    auto search = ui.input("inventory-search", "Search", state.inventory_search, "Title, author, subject", 72, false,
                           [&ui] { ui.reset_list("inventory"); });
    auto list = ui.list("inventory", results, state.inventory_book, [&ui](int id) {
        const auto& book = *ui.state.book(id);
        const int title_width = ui.wide() ? (ui.width() - 4) * 50 / 100 - 14 : ui.width() - 14;
        return ui.button("inventory-" + std::to_string(id), fit_text(book.title, title_width),
            [&ui, id] { ui.state.inventory_book = id; }, false, ui.state.inventory_book == id, "inventory", 0,
            std::to_string(ui.state.available(book)) + " free");
    }, "No inventory matches your search.", ui.short_window() ? 5 : 7);
    Elements left{std::move(search), gap(), std::move(list)};
    if (!results.empty()) {
        const auto& book = *state.book(state.inventory_book);
        const int id = book.id;
        auto less = ui.button("stock-less", "-", [&ui, id] {
            ui.result(ui.state.adjust_stock(id, -1), "Removed one copy from stock.");
        });
        auto more = ui.button("stock-more", "+", [&ui, id] {
            ui.result(ui.state.adjust_stock(id, 1), "Added one copy to stock.");
        });
        left.push_back(gap());
        left.push_back(copy(book.title, gold) | bold);
        left.push_back(copy(book.author + " / " + price_label(book.price)));
        left.push_back(copy(std::to_string(book.stock) + " on hand  /  " + std::to_string(state.reserved(id)) +
                            " reserved  /  " + std::to_string(state.available(book)) + " available"));
        left.push_back(hbox({label("Stock on hand", muted), space(2), std::move(less), space(1), std::move(more)}));
    }
    auto title = ui.input("add-title", "Title", state.add_book.title, "Book title", 90);
    auto author = ui.input("add-author", "Author", state.add_book.author, "Author name", 72);
    auto price = ui.input("add-price", "Price (PHP)", state.add_book.price, "295.50", 8);
    auto stock = ui.input("add-stock", "Stock", state.add_book.stock, "0", 3, true);
    auto add = ui.button("add-commit", "Add book", [&ui] {
        auto error = ui.state.create_book();
        if (error.empty()) {
            // Re-enter the screen to place the newly selected book in the list window.
            ui.go(Page::inventory, "inventory-" + std::to_string(ui.state.inventory_book));
            ui.notify("Book added to the fictional catalog.");
        } else ui.notify(std::move(error), true);
    }, true);
    auto add_panel = slab(vbox({
        gap(), point("ADD A TITLE", muted), gap(),
        std::move(title), std::move(author), std::move(price), std::move(stock), gap(),
        hbox({std::move(add)}), gap()
    }), rose);
    return vbox({heading("INVENTORY", "The stockroom"), ui.columns(vbox(std::move(left)), std::move(add_panel), 50)});
}

void start_pickup(Console& ui, int id) {
    ui.state.pickup_order = id;
    const auto* order = ui.state.order(id);
    if (order && order->pickup) {
        const auto& booking = *order->pickup;
        ui.state.pickup = {iso_date(booking.date), booking.time, booking.location};
    } else {
        ui.state.pickup = {iso_date(demo_today + std::chrono::days{1}), "15:30", "West reading room"};
    }
}

Element queue(Console& ui) {
    auto& state = ui.state;
    std::vector<int> results;
    for (const auto& order : state.orders) {
        if (!state.pending_only || order.status == Status::pending) results.push_back(order.id);
    }
    if (std::ranges::find(results, state.provider_order) == results.end())
        state.provider_order = results.empty() ? 0 : results.front();
    auto filter = ui.button("queue-filter", state.pending_only ? "Filter: Pending" : "Filter: All orders",
                            [&ui] { ui.state.pending_only = !ui.state.pending_only; });
    auto list = ui.list("queue", results, state.provider_order, [&ui](int id) {
        const auto& order = *ui.state.order(id);
        return hbox({space(1) | bgcolor(pigment(status_ink(order.status))),
                     ui.button("queue-" + std::to_string(id), order_ref(id), [&ui, id] { ui.state.provider_order = id; },
                               false, ui.state.provider_order == id, "queue", 0, status_name(order.status)) | xflex});
    }, state.pending_only ? "The pending queue is clear." : "No orders have been placed.", ui.short_window() ? 5 : 7);
    auto ledger = vbox({hbox({std::move(filter)}), gap(), std::move(list)});
    Element details = slab(vbox({gap(), copy("Select an order to review its details."), gap()}));
    if (const auto* order = state.order(state.provider_order)) {
        const int id = order->id;
        Elements lines{gap(), order_details(*order), gap()};
        if (order->status == Status::pending) {
            auto accept = ui.button("queue-accept", "Confirm order", [&ui, id] {
                ui.confirm("Confirm " + order_ref(id) + "?", "Confirmation reserves the requested copies in inventory.",
                           "Confirm order", [&ui, id] {
                               ui.result(ui.state.change_order(id, Status::confirmed), "Order confirmed. Copies reserved.");
                               if (ui.state.pending_only) ui.focus("queue-filter");
                           });
            }, true);
            auto reject = ui.button("queue-reject", "Reject order", [&ui, id] {
                ui.confirm("Reject " + order_ref(id) + "?", "The student will see the rejection in their order history.",
                           "Reject order", [&ui, id] {
                               ui.result(ui.state.change_order(id, Status::rejected), "Order rejected.");
                               if (ui.state.pending_only) ui.focus("queue-filter");
                           });
            });
            if (ui.width() < 46) {
                lines.push_back(hbox({std::move(accept)}));
                lines.push_back(hbox({std::move(reject)}));
            } else {
                lines.push_back(hbox({std::move(accept), space(1), std::move(reject)}));
            }
        }
        if (has_reservation(order->status)) {
            lines.push_back(hbox({ui.button("queue-pickup", "Open pickup", [&ui, id] {
                start_pickup(ui, id);
                ui.go(Page::pickups, "pickup-date");
            }, true)}));
        }
        lines.push_back(gap());
        details = slab(vbox(std::move(lines)), status_ink(order->status));
    }
    return vbox({heading("ORDER QUEUE", "Requests across the counter"),
                 ui.columns(std::move(ledger), std::move(details), 47)});
}

Element pickups(Console& ui) {
    auto& state = ui.state;
    std::vector<int> results;
    for (const auto& order : state.orders) {
        if (has_reservation(order.status)) results.push_back(order.id);
    }
    if (std::ranges::find(results, state.pickup_order) == results.end()) {
        if (results.empty()) state.pickup_order = 0;
        else start_pickup(ui, results.front());
    }
    auto list = ui.list("pickup", results, state.pickup_order, [&ui](int id) {
        const auto& order = *ui.state.order(id);
        return ui.button("pickup-" + std::to_string(id), order_ref(id), [&ui, id] {
            if (id != ui.state.pickup_order) start_pickup(ui, id);
        }, false, id == ui.state.pickup_order, "pickup", 0,
        order.pickup ? short_date(order.pickup->date) + "  " + order.pickup->time : "Unscheduled");
    }, "Confirmed orders appear here.", ui.short_window() ? 5 : 7);
    Elements left{point("ACTIVE RESERVATIONS", muted), gap(), std::move(list)};
    Element panel = slab(vbox({gap(), copy("There are no pickups to schedule."), gap()}));
    if (const auto* order = state.order(state.pickup_order)) {
        const int id = order->id;
        left.push_back(gap());
        left.push_back(order_details(*order));
        auto date = ui.input("pickup-date", "Date", state.pickup.date, "YYYY-MM-DD", 10);
        auto time = ui.input("pickup-time", "Manila time", state.pickup.time, "HH:MM", 5, true);
        auto location = ui.input("pickup-place", "Location", state.pickup.location, "Pickup desk", 80);
        auto save = ui.button("pickup-save", "Save pickup", [&ui, id] {
            ui.result(ui.state.schedule_pickup(id), "Pickup schedule saved.");
        }, true);
        Elements form{
            gap(), point("PICKUP SCHEDULE", muted), label("YYYY-MM-DD  /  24-hour time", muted), gap(),
            std::move(date), std::move(time), std::move(location), gap(), hbox({std::move(save)})
        };
        if (order->status == Status::confirmed && order->pickup) {
            form.push_back(hbox({ui.button("pickup-ready", "Mark ready", [&ui, id] {
                ui.result(ui.state.change_order(id, Status::ready), "Order marked ready for pickup.");
                ui.focus("pickup-complete");
            })}));
        }
        if (order->status == Status::ready) {
            form.push_back(hbox({ui.button("pickup-complete", "Complete pickup", [&ui, id] {
                ui.confirm("Complete " + order_ref(id) + "?",
                           "Confirm that the books were collected and the order total was paid.", "Complete pickup",
                           [&ui, id] {
                               ui.result(ui.state.change_order(id, Status::completed), "Pickup completed. Inventory updated.");
                               ui.focus("nav-" + std::to_string(static_cast<int>(Page::pickups)));
                           });
            })}));
        }
        form.push_back(gap());
        panel = slab(vbox(std::move(form)), sage);
    }
    return vbox({heading("PICKUPS", "At the reading room"),
                 ui.columns(vbox(std::move(left)), std::move(panel), 47)});
}

}

Element provider_screen(Console& ui) {
    switch (ui.state.page) {
        case Page::overview: return overview(ui);
        case Page::inventory: return inventory(ui);
        case Page::provider_orders: return queue(ui);
        default: return pickups(ui);
    }
}

}
