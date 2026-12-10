#include "ui.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace booktimer {
using namespace ftxui;

namespace {

Element heading(std::string section, std::string title) {
    return vbox({gap(), point(std::move(section), pale_rose), point(std::move(title), gold), gap()});
}

Element home(Console& ui) {
    auto& state = ui.state;
    auto shortcut = ui.button("home-new-plan", "Create a study plan", [&ui] {
        ui.set_book_for_plan(ui.state.catalog_book);
        ui.go(Page::planner, "planner-book");
    }, true);
    auto orders = ui.counter("orders", "Orders", static_cast<int>(state.orders.size()));
    std::optional<Date> upcoming;
    int active_plans = 0;
    for (const auto& plan : state.plans) {
        const Date effective = plan.deadline + std::chrono::days{plan.extension_days};
        if (effective >= state.today) {
            ++active_plans;
            if (!upcoming || effective < *upcoming) upcoming = effective;
        }
    }
    auto plans = ui.counter("plans", "Active plans", active_plans);
    auto desk = vbox({
        point("S T U D E N T   D E S K", pale_rose), gap(),
        point("The Next Chapter.", gold), gap(),
        copy("Start with a title and a deadline. BookTimer finds the last day you can buy and still leave time to study.", cream),
        gap(), hbox({std::move(shortcut)}), gap(2),
        hbox({std::move(plans), space(5), std::move(orders), space(5),
              vbox({point(upcoming ? short_date(*upcoming) : "None", gold), label("Next deadline", muted)})})
    });
    auto scene = vbox({ui.artwork(false), label("THE WINDOW SHELF", muted) | hcenter});
    return vbox({gap(ui.short_window() ? 1 : 3), ui.columns(std::move(desk), std::move(scene), 48)});
}

struct RecommendationCopy {
    std::string title;
    std::string message;
    Ink ink;
};

RecommendationCopy wording(const Preview& dates, const Book& book) {
    switch (dates.advice) {
        case Advice::buy_now:
            return {"BUY NOW", dates.slack < 0 ? "Available today. Your requested study time needs more days than remain."
                                                : "Available today. Today is the last day to buy and keep your full study window.",
                    pale_rose};
        case Advice::buy_by:
            return {"BUY BY " + short_date(dates.latest), "Copies are available. Buy by this date to preserve your study window.", gold};
        case Advice::wait_for_restock:
            return {"WAIT FOR RESTOCK", "Estimated " + short_date(*book.restock) +
                    ". The estimate fits your window. Check stock again before the cutoff.", sage};
        case Advice::use_alternative:
            return {"USE AN ALTERNATIVE", "There is no estimated restock within your buying window. Try another title or source.", pale_rose};
    }
    return {};
}

Element planner(Console& ui) {
    auto& state = ui.state;
    auto& form = state.planner;
    const auto* book = state.book(form.book_id);
    auto selector = ui.button("planner-book", "Choose book", [&ui] { ui.show_book_picker(); }, true);
    auto deadline = ui.input("planner-deadline", {}, form.deadline, "YYYY-MM-DD", 10, false);
    auto calendar = ui.button("planner-calendar", "Calendar", [&ui] { ui.show_calendar(); });
    auto study = ui.stepper("planner-study", "Study days", form.study, 0, max_plan_days);
    auto extension = ui.stepper("planner-extension", "Confirmed ext.", form.extension, 0, max_plan_days);

    const auto date = parse_date(form.deadline);
    const auto days_needed = whole_number(form.study, max_plan_days);
    const auto extra = whole_number(form.extension, max_plan_days);
    std::string validation;
    if (!book) validation = "Choose a book to preview a plan.";
    else if (!date) validation = "Enter a valid deadline as YYYY-MM-DD (1900 to 2099).";
    else if (!days_needed || !extra) validation = "Study and extension days must be whole numbers from 0 to 365.";

    auto save = ui.button("planner-save", "Save plan", [&ui, validation, date, days_needed, extra] {
        if (!validation.empty()) {
            ui.notify(validation, true);
            return;
        }
        const int id = ui.state.planner.book_id;
        const Plan plan{id, *date, *days_needed, *extra, ui.state.planner.revision};
        ui.perform([plan](Store& store) { return store.save_plan(plan); }, "Study plan saved.", [&ui, plan](int revision) {
            if (ui.state.planner.book_id == plan.book_id && ui.state.planner.revision == plan.revision)
                ui.state.planner.revision = revision;
        });
    }, true);
    auto reset = ui.button("planner-reset", "Reset inputs", [&ui] {
        const int id = ui.state.planner.book_id;
        const int revision = ui.state.planner.revision;
        ui.state.planner = {};
        ui.state.planner.book_id = id;
        ui.state.planner.revision = revision;
        ui.state.planner.deadline = iso_date(std::min(last_input_date, ui.state.today + std::chrono::days{12}));
        ui.notify("Planner inputs reset.");
    });
    auto saved = ui.button("planner-saved", "Saved plans", [&ui] { ui.show_book_picker(true); });
    const auto existing = std::ranges::find(state.plans, form.book_id, &Plan::book_id);
    const int saved_revision = existing == state.plans.end() ? 0 : existing->revision;
    // The date field stays adjacent to its calendar button at the minimum width.
    auto date_row = hbox({std::move(deadline) | size(WIDTH, EQUAL, 16), space(1), std::move(calendar)});
    Elements form_lines{
        point("PLAN INPUTS", muted), gap(), hbox({std::move(selector)}),
        copy(book ? book->title : "No title selected", cream), gap(),
        label("Deadline (YYYY-MM-DD)", muted), std::move(date_row), gap(),
        std::move(study), std::move(extension), gap(),
        hbox({std::move(save), space(2), std::move(reset)}), hbox({std::move(saved)})
    };
    if (saved_revision != form.revision) {
        form_lines.push_back(copy("The saved plan changed. Reload to edit its latest version.", pale_rose));
        form_lines.push_back(hbox({ui.button("planner-reload", "Reload plan", [&ui] {
            ui.set_book_for_plan(ui.state.planner.book_id);
        })}));
    }
    if (saved_revision && saved_revision == form.revision) {
        form_lines.push_back(hbox({ui.button("planner-remove", "Remove plan", [&ui, id = form.book_id, saved_revision] {
            ui.confirm("Remove this study plan?", "You can create a new plan for the same title later.",
                       "Remove plan", [&ui, id, saved_revision] {
                ui.mutate([id, saved_revision](Store& store) { store.remove_plan(id, saved_revision); },
                          "Study plan removed.", [&ui, id] {
                              if (ui.state.planner.book_id == id) ui.set_book_for_plan(id);
                          });
            });
        })}));
    }
    auto form_panel = vbox(std::move(form_lines));

    Element recommendation;
    if (validation.empty()) {
        const Preview dates = preview(*date, *days_needed, *extra, state.today, state.available(*book), book->restock);
        auto guidance = wording(dates, *book);
        const auto rolling = std::lround(ui.motion.slide("planner-slack", dates.slack, 410, 0));
        const auto meter = ui.motion.slide("planner-meter", std::clamp(dates.slack / 14.0, 0.0, 1.0), 430, 0);
        const auto tint = ui.motion.slide("planner-tint", guidance.ink.g / 255.0, 300, 0.1);
        const Ink accent = blend(pale_rose, gold, std::clamp((tint - 0.56) * 4, 0.0, 1.0));
        const int bars = ui.width() >= 101 ? 22 : 16;
        std::string fill;
        std::string track;
        for (int i = 0; i < bars; ++i) {
            if (i < std::lround(meter * bars)) fill += state.ascii ? "=" : "━";
            else track += state.ascii ? "-" : "─";
        }
        Elements recommendation_lines{
            gap(), point("LIVE RECOMMENDATION", muted), gap(),
            point(std::move(guidance.title), guidance.ink),
            copy(std::move(guidance.message)), gap(),
            detail("Adjusted", iso_date(dates.adjusted)),
            detail("Latest buy", iso_date(dates.latest)), gap(),
            point("SLACK  " + std::to_string(rolling) + (rolling == 1 || rolling == -1 ? " day" : " days"), guidance.ink),
            hbox({label(std::move(fill), guidance.ink), label(std::move(track), border)}),
            label(dates.slack < 0 ? "Short of the study window" : "Time before the latest buy date", muted)
        };
        if (const auto pickup = late_pickup(state.orders, book->id, state.today, dates.latest)) {
            recommendation_lines.push_back(gap());
            recommendation_lines.push_back(copy("Earliest scheduled pickup is " + short_date(*pickup) +
                                                ", after the latest buy date.", pale_rose));
        }
        recommendation_lines.push_back(gap());
        recommendation = slab(vbox(std::move(recommendation_lines)), accent);
    } else {
        recommendation = slab(vbox({gap(), point("CHECK YOUR INPUTS", pale_rose), gap(),
                                    copy(validation, cream), gap()}), pale_rose);
    }
    return vbox({heading("STUDY PLANNER", "Find your buying window"),
                 ui.columns(std::move(form_panel), std::move(recommendation), 50)});
}

Element catalog(Console& ui) {
    auto& state = ui.state;
    std::vector<int> results;
    for (const auto& book : state.books) if (matches(book, state.catalog_search)) results.push_back(book.id);
    if (!state.catalog_book && !results.empty()) {
        state.catalog_book = results.front();
        state.quantity = 1;
    }
    auto search = ui.input("catalog-search", "Search", state.catalog_search, "Title, author, subject", 72, false,
                           [&ui] { ui.reset_list("catalog"); });
    auto list = ui.list("catalog", results, state.catalog_book, [&ui](int id) {
        const auto& book = *ui.state.book(id);
        const int stock = ui.state.available(book);
        const int title_width = ui.wide() ? (ui.width() - 4) * 51 / 100 - 14 : ui.width() - 14;
        return ui.button("catalog-" + std::to_string(id), fit_text(book.title, title_width), [&ui, id] {
            if (ui.state.catalog_book != id) ui.state.quantity = 1;
            ui.state.catalog_book = id;
        }, false, ui.state.catalog_book == id, "catalog", 0, stock > 0 ? std::to_string(stock) + " left" : "Out",
           ui.book_activity(id));
    }, state.books.empty() ? "Nothing on the shelves yet." : "No titles match your search.", ui.short_window() ? 5 : 7);
    auto shelf = vbox({std::move(search), gap(), std::move(list)});

    Element panel = slab(vbox({gap(), copy("Select a title to see its price and availability."), gap()}));
    if (const auto* selected = state.book(state.catalog_book)) {
        const auto& book = *selected;
        const int id = book.id;
        const int available = state.available(book);
        Elements lines{
            gap(), copy(book.title, gold) | bold, copy(book.author), copy(book.subject), gap(),
            point(price_label(book.price)), label(available > 0 ? std::to_string(available) + " available" : "Out of stock",
                                                  available > 0 ? sage : pale_rose)
        };
        if (book.restock && available == 0) lines.push_back(label("Estimated restock " + short_date(*book.restock), muted));
        if (available > 0) {
            auto less = ui.button("qty-less", "-", [&ui] { ui.state.quantity = std::max(1, ui.state.quantity - 1); });
            auto more = ui.button("qty-more", "+", [&ui, available] {
                if (ui.state.quantity < available) ++ui.state.quantity;
            });
            lines.push_back(gap());
            lines.push_back(hbox({label("Copies", muted), space(2), std::move(less), space(1),
                                 point(std::to_string(state.quantity)), space(1), std::move(more)}));
        }
        auto plan = ui.button("catalog-plan", "Create Study Plan", [&ui, id] {
            ui.set_book_for_plan(id);
            ui.go(Page::planner, "planner-book");
        }, true);
        lines.push_back(gap());
        lines.push_back(hbox({std::move(plan)}));
        if (available > 0 && state.quantity <= available) {
            auto order = ui.button("catalog-order", "Order Book", [&ui, id] {
                const auto* item = ui.state.book(id);
                if (!item) return;
                const int qty = ui.state.quantity;
                auto& attempt = ui.state.checkout;
                if (!attempt || attempt->book_id != id || attempt->quantity != qty || attempt->price != item->price) {
                    try { attempt = Checkout{id, qty, item->price, random_code()}; }
                    catch (const StoreError& error) { ui.notify(error.what(), true); return; }
                }
                ui.confirm("Place order?", item->title + " / " + std::to_string(qty) + " copies / " +
                           price_label(std::int64_t{qty} * item->price) + ". Pay at pickup when confirmed.", "Place order",
                           [&ui, checkout = *attempt] {
                               ui.perform([checkout](Store& store) {
                                   return store.place_order(checkout.book_id, checkout.quantity, checkout.price, checkout.key);
                               }, {}, [&ui, checkout](int order) {
                                   if (ui.state.checkout && ui.state.checkout->key == checkout.key) ui.state.checkout.reset();
                                   if (ui.state.page == Page::books && ui.state.catalog_book == checkout.book_id) {
                                       ui.state.student_order = order;
                                       ui.go(Page::student_orders, "history-" + std::to_string(order));
                                   }
                                   ui.notify("Order " + order_ref(order) + " placed.");
                               });
                           });
            });
            lines.push_back(hbox({std::move(order)}));
        } else if (available > 0) {
            lines.push_back(copy("Lower the quantity to the available copies.", pale_rose));
        }
        lines.push_back(gap());
        panel = slab(vbox(std::move(lines)), available > 0 ? sage : rose);
    }
    return vbox({heading("BOOK CATALOG", "Browse the shelves"), ui.columns(std::move(shelf), std::move(panel), 51)});
}

Element history(Console& ui) {
    auto& state = ui.state;
    std::vector<int> results;
    for (const auto& order : state.orders) {
        if (!state.open_orders_only || active(order.status)) results.push_back(order.id);
    }
    if (!state.order(state.student_order)) {
        state.student_order = results.empty() ? 0 : results.front();
    }
    auto filter = ui.button("history-filter", state.open_orders_only ? "Filter: Open orders" : "Filter: All orders",
                            [&ui] { ui.state.open_orders_only = !ui.state.open_orders_only; });
    auto list = ui.list("history", results, state.student_order, [&ui](int id) {
        const auto& order = *ui.state.order(id);
        return hbox({space(1) | bgcolor(pigment(ui.order_activity(order))),
                     ui.button("history-" + std::to_string(id), order_ref(id), [&ui, id] { ui.state.student_order = id; },
                               false, ui.state.student_order == id, "history", 0, status_name(order.status)) | xflex});
    }, state.open_orders_only ? "You have no open orders." : "You have no orders yet.", ui.short_window() ? 5 : 7);
    auto ledger = vbox({hbox({std::move(filter)}), gap(), std::move(list)});
    Element panel = slab(vbox({gap(), copy("Order details and pickup instructions appear here."), gap()}));
    if (const auto* order = state.order(state.student_order)) {
        Elements lines{gap(), order_details(*order)};
        if (order->status == Status::pending || order->status == Status::confirmed) {
            const int id = order->id;
            lines.push_back(gap());
            lines.push_back(hbox({ui.button("history-cancel", "Cancel order", [&ui, id, revision = order->revision] {
                ui.confirm("Cancel " + order_ref(id) + "?", "The order will stay in your history. Any reserved copies will be released.",
                           "Cancel order", [&ui, id, revision] {
                               ui.mutate([id, revision](Store& store) { store.change_order(id, revision, Status::cancelled); },
                                         "Order cancelled.");
                           });
            })}));
        }
        lines.push_back(gap());
        panel = slab(vbox(std::move(lines)), status_ink(order->status));
    }
    return vbox({heading("ORDERS", "Your order history"), ui.columns(std::move(ledger), std::move(panel), 47)});
}

}

Element student_screen(Console& ui) {
    switch (ui.state.page) {
        case Page::home: return home(ui);
        case Page::planner: return planner(ui);
        case Page::books: return catalog(ui);
        default: return history(ui);
    }
}

}
