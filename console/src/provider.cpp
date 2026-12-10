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
    if (watch.size() == 3) watch.push_back(label(state.books.empty() ? "The catalog is empty." :
                                                "Every title has copies available.", sage));
    watch.push_back(gap());
    return vbox({gap(ui.short_window() ? 1 : 3),
                 ui.columns(std::move(summary), slab(vbox(std::move(watch)), rose), 55)});
}

Element inventory(Console& ui) {
    auto& state = ui.state;
    std::vector<int> results;
    for (const auto& book : state.books) if (matches(book, state.inventory_search)) results.push_back(book.id);
    if (!state.inventory_book && !results.empty())
        state.inventory_book = results.front();
    auto search = ui.input("inventory-search", "Search", state.inventory_search, "Title, author, subject", 72, false,
                           [&ui] { ui.reset_list("inventory"); });
    auto list = ui.list("inventory", results, state.inventory_book, [&ui](int id) {
        const auto& book = *ui.state.book(id);
        const int title_width = ui.wide() ? (ui.width() - 4) * 50 / 100 - 14 : ui.width() - 14;
        return ui.button("inventory-" + std::to_string(id), fit_text(book.title, title_width),
            [&ui, id] { ui.state.inventory_book = id; }, false, ui.state.inventory_book == id, "inventory", 0,
            std::to_string(ui.state.available(book)) + " free", ui.book_activity(id));
    }, state.books.empty() ? "Add the first title to your catalog." : "No inventory matches your search.",
       ui.short_window() ? 5 : 7);
    Elements left{std::move(search), gap(), std::move(list)};
    if (const auto* selected = state.book(state.inventory_book)) {
        const auto& book = *selected;
        const int id = book.id;
        auto less = ui.button("stock-less", "-", [&ui, id] {
            ui.mutate([id](Store& store) { store.adjust_stock(id, -1); }, "Removed one copy from stock.");
        });
        auto more = ui.button("stock-more", "+", [&ui, id] {
            ui.mutate([id](Store& store) { store.adjust_stock(id, 1); }, "Added one copy to stock.");
        });
        left.push_back(gap());
        left.push_back(copy(book.title, gold) | bold);
        left.push_back(copy(book.author + " / " + price_label(book.price)));
        left.push_back(copy(std::to_string(book.stock) + " on hand  /  " + std::to_string(book.reserved) +
                            " reserved  /  " + std::to_string(state.available(book)) + " available"));
        left.push_back(hbox({label("Stock on hand", muted), space(2), std::move(less), space(1), std::move(more)}));
        left.push_back(hbox({ui.button("inventory-edit", id == state.editing_book ? "Reload book" : "Edit book", [&ui, id] {
            const auto* item = ui.state.book(id);
            if (!item) return;
            ui.state.editing_book = id;
            ui.state.editing_revision = item->revision;
            ui.state.add_book = {item->title, item->author, edit_price(item->price), std::to_string(item->stock),
                                 item->restock ? iso_date(*item->restock) : ""};
            ui.focus("add-title");
        })}));
    }
    auto title = ui.input("add-title", "Title", state.add_book.title, "Book title", 90);
    auto author = ui.input("add-author", "Author", state.add_book.author, "Author name", 72);
    auto price = ui.input("add-price", "Price (PHP)", state.add_book.price, "295.50", 8);
    auto stock = ui.input("add-stock", "Stock", state.add_book.stock, "0", 3, true);
    auto restock = ui.input("add-restock", "Restock", state.add_book.restock, "YYYY-MM-DD", 10);
    auto add = ui.button("add-commit", state.editing_book ? "Save book" : "Add book", [&ui] {
        const int id = ui.state.editing_book;
        const int revision = ui.state.editing_revision;
        ui.perform([id, revision, form = ui.state.add_book](Store& store) {
            return store.save_book(id, revision, form);
        }, id ? "Book updated." : "Book added to the catalog.", [&ui, id, revision](int saved) {
            if (ui.state.editing_book != id || ui.state.editing_revision != revision) return;
            if (!id) {
                ui.state.add_book = {};
                ui.state.inventory_book = saved;
            } else {
                ui.state.editing_revision = revision + 1;
            }
        });
    }, true);
    Elements editor{
        gap(), point(state.editing_book ? "EDIT A TITLE" : "ADD A TITLE", muted), gap(),
        std::move(title), std::move(author), std::move(price), std::move(stock), std::move(restock), gap(),
        hbox({std::move(add)})
    };
    if (state.editing_book) {
        const auto* book = state.book(state.editing_book);
        if (book && book->revision != state.editing_revision)
            editor.push_back(copy("Book changed elsewhere. The draft is intact. Reload the title to start from its latest values.", pale_rose));
        editor.push_back(hbox({ui.button("inventory-new", "Back to add", [&ui] {
            ui.state.editing_book = 0;
            ui.state.editing_revision = 0;
            ui.state.add_book = {};
            ui.focus("add-title");
        })}));
    }
    editor.push_back(gap());
    auto add_panel = slab(vbox(std::move(editor)), rose);
    return vbox({heading("INVENTORY", "The stockroom"), ui.columns(vbox(std::move(left)), std::move(add_panel), 50)});
}

void start_pickup(Console& ui, int id) {
    ui.state.pickup_order = id;
    const auto* order = ui.state.order(id);
    if (order && order->pickup) {
        const auto& booking = *order->pickup;
        ui.state.pickup = {iso_date(booking.date), booking.time, booking.location, order->revision};
    } else if (order) {
        ui.state.pickup = {iso_date(std::min(last_input_date, ui.state.today + std::chrono::days{1})),
                           "15:30", "", order->revision};
    }
}

Element queue(Console& ui) {
    auto& state = ui.state;
    std::vector<int> results;
    for (const auto& order : state.orders) {
        if (!state.pending_only || order.status == Status::pending) results.push_back(order.id);
    }
    if (!state.order(state.provider_order))
        state.provider_order = results.empty() ? 0 : results.front();
    auto filter = ui.button("queue-filter", state.pending_only ? "Filter: Pending" : "Filter: All orders",
                            [&ui] { ui.state.pending_only = !ui.state.pending_only; });
    auto list = ui.list("queue", results, state.provider_order, [&ui](int id) {
        const auto& order = *ui.state.order(id);
        return hbox({space(1) | bgcolor(pigment(ui.order_activity(order))),
                     ui.button("queue-" + std::to_string(id), order_ref(id), [&ui, id] { ui.state.provider_order = id; },
                               false, ui.state.provider_order == id, "queue", 0, status_name(order.status)) | xflex});
    }, state.pending_only ? "The pending queue is clear." : "No orders have been placed.", ui.short_window() ? 5 : 7);
    auto ledger = vbox({hbox({std::move(filter)}), gap(), std::move(list)});
    Element details = slab(vbox({gap(), copy("Select an order to review its details."), gap()}));
    if (const auto* order = state.order(state.provider_order)) {
        const int id = order->id;
        Elements lines{gap(), order_details(*order), detail("Student", order->student_name), gap()};
        if (order->status == Status::pending) {
            auto accept = ui.button("queue-accept", "Confirm order", [&ui, id, revision = order->revision] {
                ui.confirm("Confirm " + order_ref(id) + "?", "Confirmation reserves the requested copies in inventory.",
                           "Confirm order", [&ui, id, revision] {
                               ui.mutate([id, revision](Store& store) { store.change_order(id, revision, Status::confirmed); },
                                         "Order confirmed. Copies reserved.");
                           });
            }, true);
            auto reject = ui.button("queue-reject", "Reject order", [&ui, id, revision = order->revision] {
                ui.confirm("Reject " + order_ref(id) + "?", "The student will see the rejection in their order history.",
                           "Reject order", [&ui, id, revision] {
                               ui.mutate([id, revision](Store& store) { store.change_order(id, revision, Status::rejected); },
                                         "Order rejected.");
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
                if (ui.state.pickup_order != id) start_pickup(ui, id);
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
    if (!state.order(state.pickup_order)) {
        if (results.empty()) state.pickup_order = 0;
        else start_pickup(ui, results.front());
    }
    auto list = ui.list("pickup", results, state.pickup_order, [&ui](int id) {
        const auto& order = *ui.state.order(id);
        return ui.button("pickup-" + std::to_string(id), order_ref(id), [&ui, id] {
            if (id != ui.state.pickup_order) start_pickup(ui, id);
        }, false, id == ui.state.pickup_order, "pickup", 0,
        order.pickup ? short_date(order.pickup->date) + "  " + order.pickup->time : "Unscheduled",
        ui.order_activity(order));
    }, "Confirmed orders appear here.", ui.short_window() ? 5 : 7);
    Elements left{point("ACTIVE RESERVATIONS", muted), gap(), std::move(list)};
    Element panel = slab(vbox({gap(), copy("There are no pickups to schedule."), gap()}));
    if (const auto* order = state.order(state.pickup_order)) {
        const int id = order->id;
        left.push_back(gap());
        left.push_back(order_details(*order));
        if (!has_reservation(order->status)) {
            panel = slab(vbox({gap(), copy("This order no longer has an active pickup."), gap()}));
            return vbox({heading("PICKUPS", "At the reading room"),
                         ui.columns(vbox(std::move(left)), std::move(panel), 47)});
        }
        auto date = ui.input("pickup-date", "Date", state.pickup.date, "YYYY-MM-DD", 10);
        auto time = ui.input("pickup-time", "Manila time", state.pickup.time, "HH:MM", 5, true);
        auto location = ui.input("pickup-place", "Location", state.pickup.location, "Pickup desk", 80);
        auto save = ui.button("pickup-save", "Save pickup", [&ui, id] {
            const auto draft = ui.state.pickup;
            ui.mutate([id, draft](Store& store) { store.schedule_pickup(id, draft); },
                      "Pickup schedule saved.", [&ui, id, revision = draft.revision] {
                if (ui.state.pickup_order == id && ui.state.pickup.revision == revision)
                    ui.state.pickup.revision = revision + 1;
            });
        }, true);
        Elements form{
            gap(), point("PICKUP SCHEDULE", muted), label("YYYY-MM-DD  /  24-hour time", muted), gap(),
            std::move(date), std::move(time), std::move(location), gap(), hbox({std::move(save)})
        };
        if (state.pickup.revision != order->revision) {
            form.push_back(copy("Pickup changed elsewhere. Reload the schedule before saving.", pale_rose));
            form.push_back(hbox({ui.button("pickup-reload", "Reload schedule", [&ui, id] { start_pickup(ui, id); })}));
        }
        if (order->status == Status::confirmed && order->pickup) {
            form.push_back(hbox({ui.button("pickup-ready", "Mark ready", [&ui, id, revision = order->revision] {
                ui.mutate([id, revision](Store& store) { store.change_order(id, revision, Status::ready); },
                          "Order marked ready for pickup.", [&ui, id, revision] {
                    if (ui.state.pickup_order == id && ui.state.pickup.revision == revision)
                        ++ui.state.pickup.revision;
                    if (ui.state.page == Page::pickups && ui.state.pickup_order == id) ui.focus("pickup-complete");
                });
            })}));
        }
        if (order->status == Status::ready) {
            form.push_back(hbox({ui.button("pickup-complete", "Complete pickup", [&ui, id, revision = order->revision] {
                ui.confirm("Complete " + order_ref(id) + "?",
                           "Confirm that the books were collected and the order total was paid.", "Complete pickup",
                           [&ui, id, revision] {
                               ui.mutate([id, revision](Store& store) { store.change_order(id, revision, Status::completed); },
                                         "Pickup completed. Payment recorded.");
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
