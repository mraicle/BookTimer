#include "store.hpp"

#include <sqlite3.h>

#include <algorithm>
#include <array>
#include <barrier>
#include <chrono>
#include <filesystem>
#include <future>
#include <iostream>
#include <random>
#include <thread>

namespace {

using namespace booktimer;
using namespace std::chrono;
using namespace std::chrono_literals;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

bool rejected(const auto& action, std::string_view expected) {
    try { action(); }
    catch (const StoreError& error) { return std::string_view(error.what()).find(expected) != std::string_view::npos; }
    return false;
}

void dates() {
    require(parse_date("2028-02-29").has_value() && !parse_date("2026-02-29"), "leap-day validation");
    require(!parse_date("2026-12-1") && !whole_number("-0", 365), "strict text validation");
    require(manila_date(demo_today + 15h + 59min) == demo_today &&
            manila_date(demo_today + 16h) == demo_today + days{1}, "Manila midnight");
    const auto planned = preview(demo_today + days{12}, 7, 2, demo_today, 3, {});
    require(planned.adjusted == demo_today + days{14} && planned.latest == demo_today + days{7} &&
            planned.slack == 7 && planned.advice == Advice::buy_by, "extension and buy-by");
    require(preview(demo_today + days{7}, 7, 0, demo_today, 3, {}).advice == Advice::buy_now, "zero slack");
    require(preview(demo_today, 2, 0, demo_today, 1, {}).slack == -2, "negative slack");
    const auto cutoff = demo_today + days{4};
    require(preview(cutoff, 0, 0, demo_today, 0, cutoff).advice == Advice::wait_for_restock, "restock on cutoff");
    require(preview(cutoff, 0, 0, demo_today, 0, cutoff + days{1}).advice == Advice::use_alternative, "late restock");
    require(preview(cutoff, 0, 0, demo_today, 0, demo_today - days{1}).advice == Advice::use_alternative, "stale restock");
    require(price_label(std::int64_t{999} * 9999999) == "PHP 99899990.01", "64-bit total");
}

Order order(Store& store, int id) {
    const auto view = store.snapshot();
    const auto match = std::ranges::find(view.orders, id, &Order::id);
    if (match == view.orders.end()) throw std::runtime_error("Order missing from a permitted view");
    return *match;
}

void persistence(const std::filesystem::path& folder) {
    const std::string password = "test-only-" + std::to_string(std::random_device{}()) + "-passphrase";
    const StoreOptions path{folder / "test.sqlite3", false, false, demo_today};
    const StoreOptions setup{path.path, false, true, demo_today};
    std::barrier first_run(2);
    auto enter = [&] {
        first_run.arrive_and_wait();
        for (int i = 0; i < 8; ++i) {
            try { return Store(path).snapshot().books.empty(); }
            catch (const StoreError& error) { if (!error.retry) throw; }
            std::this_thread::sleep_for(40ms);
        }
        return false;
    };
    auto start_a = std::async(std::launch::async, enter);
    auto start_b = std::async(std::launch::async, enter);
    require(start_a.get() && start_b.get(), "concurrent empty startup");

    Store first(path);
    Store second(setup);
    require(rejected([&] { first.create_provider("desk", "Provider", password); }, "unavailable"),
            "provider setup requires a launch flag");
    std::barrier setup_start(2);
    auto provision = [&] {
        setup_start.arrive_and_wait();
        Store provider(setup);
        try { provider.create_provider("desk", "Provider", password); return true; }
        catch (const StoreError& error) {
            const auto message = std::string_view(error.what());
            require(message.find("already exists") != std::string_view::npos ||
                    message.find("unavailable") != std::string_view::npos, "concurrent provider setup conflict");
            return false;
        }
    };
    auto setup_a = std::async(std::launch::async, provision);
    auto setup_b = std::async(std::launch::async, provision);
    require(setup_a.get() != setup_b.get(), "exactly one Provider created during first run");
    require(rejected([&] { second.create_provider("otherdesk", "Other Provider", password); }, "unavailable"),
            "only one Provider");
    first.register_student("alice", "Alice", password);
    require(rejected([&] { second.register_student("ALICE", "Duplicate", password); }, "already registered"),
            "case-insensitive unique usernames");
    second.register_student("bob", "Bob", password);
    require(rejected([&] { first.sign_in("alice", "invalid"); }, "incorrect"), "wrong credential");
    require(rejected([&] { first.sign_in("unknown", password); }, "incorrect"), "unknown user");
    first.sign_in("ALICE", password);
    second.sign_in("desk", password);
    Store bob(path);
    bob.sign_in("bob", password);
    require(first.snapshot().books.empty() && first.snapshot().orders.empty(), "empty default catalog and orders");
    require(rejected([&] { first.save_book(0, 0, {"Forbidden", "Test", "4", "1", ""}); }, "cannot"),
            "Student cannot add books");
    const int v = first.data_version();
    const int book = second.save_book(0, 0, {"Last Copy", "Writer", "9.75", "1", ""});
    require(first.data_version() != v && first.snapshot().books.front().id == book, "database change detection");
    first.save_plan({book, demo_today + days{11}, 4, 2});
    const auto plan = first.snapshot().plans.front();
    require(bob.snapshot().plans.empty() && second.snapshot().plans.empty(), "private study plans");
    require(rejected([&] { bob.remove_plan(book, plan.revision); }, "unavailable"), "private plan write");
    first.remove_plan(book, plan.revision);
    first.save_plan({book, demo_today + days{13}, 3, 0});
    require(rejected([&] { first.save_plan(plan); }, "changed"), "stale deleted and recreated plan");

    const auto request = random_code();
    std::barrier checkout_start(2);
    auto checkout = [&] {
        Store student(path);
        student.sign_in("alice", password);
        checkout_start.arrive_and_wait();
        return student.place_order(book, 1, 975, request);
    };
    auto order_a = std::async(std::launch::async, checkout);
    auto order_b = std::async(std::launch::async, checkout);
    const int a = order_a.get();
    require(order_b.get() == a, "concurrent retry shares one order");
    require(rejected([&] { first.place_order(book, 2, 975, request); }, "already used"), "same key different quote");
    const int b = bob.place_order(book, 1, 975, request);
    require(b != a, "submission keys are scoped to the student");
    require(first.snapshot().orders.size() == 1 && bob.snapshot().orders.size() == 1 &&
            second.snapshot().orders.size() == 2, "private student orders and full Provider queue");
    require(rejected([&] { bob.change_order(a, 1, Status::cancelled); }, "unavailable"), "private cancellation");
    require(rejected([&] { first.change_order(a, 1, Status::confirmed); }, "cannot"), "Provider-only confirmation");
    require(first.snapshot().books.front().reserved == 0, "pending orders do not reserve");
    std::barrier start(2);
    auto confirm = [&](int id) {
        Store provider(path);
        provider.sign_in("desk", password);
        start.arrive_and_wait();
        try { provider.change_order(id, 1, Status::confirmed); return id; }
        catch (const StoreError& error) {
            require(std::string_view(error.what()).find("enough") != std::string_view::npos, "last-copy rejection");
            return 0;
        }
    };
    auto confirm_a = std::async(std::launch::async, confirm, a);
    auto confirm_b = std::async(std::launch::async, confirm, b);
    const int a_result = confirm_a.get();
    const int b_result = confirm_b.get();
    require((a_result != 0) != (b_result != 0), "exactly one concurrent confirmation");
    const int winner = a_result ? a : b;
    const int loser = winner == a ? b : a;
    auto& owner = winner == a ? first : bob;
    require(second.snapshot().books.front().reserved == 1, "all-or-nothing reservation");
    require(rejected([&] { second.adjust_stock(book, -1); }, "reserved"), "stock floor");
    owner.change_order(winner, 2, Status::cancelled);
    require(second.snapshot().books.front().reserved == 0 && order(second, winner).status == Status::cancelled,
            "cancellation releases stock and preserves history");
    second.change_order(loser, 1, Status::confirmed);
    require(rejected([&] { second.change_order(loser, 1, Status::rejected); }, "changed"), "stale order mutation");
    require(rejected([&] { second.change_order(loser, 2, Status::ready); }, "assign"), "required pickup");
    second.schedule_pickup(loser, {"2026-12-11", "15:30", "Reading room", 2});
    const auto pickup_orders = (loser == a ? first : bob).snapshot().orders;
    require(late_pickup(pickup_orders, book, demo_today, demo_today) == demo_today + days{1},
            "a late scheduled pickup gets a warning");
    require(!late_pickup(pickup_orders, book, demo_today, demo_today + days{1}),
            "a pickup on the cutoff is timely");
    require(rejected([&] { second.schedule_pickup(loser, {"2026-12-12", "15:30", "Elsewhere", 2}); }, "changed"),
            "stale pickup mutation");
    second.save_book(book, 1, {"Updated title", "Writer", "12.00", "1", "2026-12-17"});
    require(rejected([&] { first.place_order(book, 1, 975, random_code()); }, "price changed"), "stale price");
    require(rejected([&] { first.place_order(book, 1, 975, "invalid"); }, "valid submission"), "malformed key");
    require(rejected([&] { second.save_book(book, 1, {"Stale", "Writer", "12.00", "1", ""}); }, "changed"),
            "stale catalog edit");
    second.change_order(loser, 3, Status::ready);
    std::barrier payment_start(2);
    auto complete = [&] {
        Store provider(path);
        provider.sign_in("desk", password);
        payment_start.arrive_and_wait();
        try { provider.change_order(loser, 4, Status::completed); return true; }
        catch (const StoreError& error) {
            require(std::string_view(error.what()).find("changed") != std::string_view::npos, "stale payment rejection");
            return false;
        }
    };
    auto complete_a = std::async(std::launch::async, complete);
    auto complete_b = std::async(std::launch::async, complete);
    require(complete_a.get() != complete_b.get(), "concurrent payment records exactly once");
    const auto completed = order(second, loser);
    require(completed.status == Status::completed && completed.paid == 975 && completed.title == "Last Copy" &&
            completed.unit_price == 975, "payment and price snapshots");
    const auto physical = second.snapshot().books.front();
    require(physical.stock == 0 && physical.reserved == 0, "completion consumes stock and releases reservation");

    sqlite3* locked = nullptr;
    const auto native_path = path.path.u8string();
    require(sqlite3_open(reinterpret_cast<const char*>(native_path.c_str()), &locked) == SQLITE_OK, "open isolated lock connection");
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> lock(locked, sqlite3_close);
    require(sqlite3_exec(locked, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK, "hold a writer lock");
    require(first.snapshot().books.size() == 1, "WAL reader during write lock");
    const auto started = steady_clock::now();
    require(rejected([&] { second.adjust_stock(book, 1); }, "busy"), "bounded lock handling");
    require(steady_clock::now() - started < 1s, "database lock timeout");
    require(sqlite3_exec(locked, "ROLLBACK", nullptr, nullptr, nullptr) == SQLITE_OK, "release lock");
    second.adjust_stock(book, 1);
    const int retried = (loser == a ? first : bob).place_order(book, 1, 975, request);
    require(retried == loser && second.snapshot().orders.size() == 2, "recorded quote survives retry after price changes");

    first.sign_out();
    require(first.snapshot().books.empty() && first.snapshot().orders.empty(), "logout clears account data");
    Store reopened(path);
    reopened.sign_in("desk", password);
    require(order(reopened, loser).paid == 975 && reopened.snapshot().books.front().stock == 1, "persists on reopen");
    require(sqlite3_exec(locked, "DROP TABLE order_submissions; PRAGMA user_version=1;", nullptr, nullptr, nullptr) ==
            SQLITE_OK, "construct isolated v1 database with history");
    Store migrated(path);
    migrated.sign_in("desk", password);
    require(order(migrated, loser).paid == 975 && migrated.snapshot().books.front().stock == 1 &&
            migrated.snapshot().orders.size() == 2, "v1 migration preserves history and stock");
    const StoreOptions demo{folder / "demo.sqlite3", true, false, demo_today};
    Store demo_store(demo);
    demo_store.register_student("fictional", "Fictional Reader", password);
    demo_store.sign_in("fictional", password);
    require(demo_store.snapshot().books.size() == 5 && reopened.snapshot().books.size() == 1, "separate opt-in demo");
    require(rejected([&] { Store({path.path, true, false, demo_today}); }, "separate"), "normal file cannot be seeded");
    const DemoPasswords demo_passwords{random_code(), random_code()};
    const StoreOptions rehearsal{folder / "presentation.sqlite3", true, false, demo_today};
    Store presentation(rehearsal, &demo_passwords);
    presentation.sign_in("demo-student", demo_passwords.student);
    const auto fixtures = presentation.snapshot();
    require(fixtures.account->role == Role::student && fixtures.plans.size() == 4 && fixtures.orders.size() == 1,
            "seeded presentation account, plans and history");
    const std::array expected{Advice::buy_now, Advice::buy_by, Advice::wait_for_restock, Advice::use_alternative};
    for (std::size_t i = 0; i < fixtures.plans.size(); ++i) {
        const auto& p = fixtures.plans[i];
        const auto& book = fixtures.books[i];
        require(preview(p.deadline, p.study_days, p.extension_days, demo_today, book.stock - book.reserved,
                        book.restock).advice == expected[i], "presentation recommendation");
    }
    require(rejected([&] { Store(rehearsal, &demo_passwords); }, "already exists"), "existing demo stays intact");
    require(rejected([&] { Store({folder / "booktimer.sqlite3", false, false, demo_today}); }, "separate"),
            "Web Edition filename refused before opening");
    {
        // This is a synthetic marker file, not any of the Web Edition databases.
        sqlite3* fixture = nullptr;
        const auto foreign_path = folder / "foreign.sqlite3";
        const auto foreign_utf8 = foreign_path.u8string();
        require(sqlite3_open(reinterpret_cast<const char*>(foreign_utf8.c_str()), &fixture) == SQLITE_OK,
                "open isolated foreign database fixture");
        std::unique_ptr<sqlite3, decltype(&sqlite3_close)> fake(fixture, sqlite3_close);
        require(sqlite3_exec(fixture, "CREATE TABLE sample(id INTEGER); PRAGMA application_id=1112233037;",
                             nullptr, nullptr, nullptr) == SQLITE_OK, "write simulated Web Edition marker");
        fake.reset();
        require(rejected([&] { Store({foreign_path, false, false, demo_today}); }, "separate"),
                "renamed Web Edition marker refused");
        require(!std::filesystem::exists(foreign_path.string() + "-wal"), "foreign journal is untouched");
    }
}

}

int main(int argc, char** argv) {
    try {
        require(argc == 2, "Supply an isolated build directory.");
        dates();
        const auto name = "model-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
                          "-" + std::to_string(std::random_device{}());
        persistence(std::filesystem::absolute(argv[1]) / "test-data" / name);
        std::cout << "Scheduling, authentication, concurrent inventory, locking, payment and persistence passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
