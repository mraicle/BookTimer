#pragma once

#include "schedule.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace booktimer {

enum class Page { startup, roles, settings, registration, provider_setup, home, planner, books, student_orders,
                  overview, inventory, provider_orders, pickups };
enum class Status { pending, confirmed, ready, completed, cancelled, rejected };
enum class Role { student, provider };

struct Account {
    int id;
    std::string username;
    std::string name;
    Role role;
};

struct Book {
    int id;
    std::string title;
    std::string author;
    std::string subject;
    int price;
    int stock;
    std::optional<Date> restock;
    int reserved = 0;
    int revision = 1;
};

struct Pickup {
    Date date;
    std::string time;
    std::string location;
};

struct Order {
    int id;
    int book_id;
    std::string title;
    int quantity;
    int unit_price;
    Status status;
    std::optional<Pickup> pickup;
    std::string note;
    std::string student_name;
    std::string author;
    int revision = 1;
    std::optional<std::int64_t> paid;
};

struct Plan {
    int book_id;
    Date deadline;
    int study_days;
    int extension_days;
    int revision = 0;
};

struct PlannerForm {
    int book_id = 0;
    std::string deadline;
    std::string study = "7";
    std::string extension = "0";
    int revision = 0;
};

struct BookForm {
    std::string title;
    std::string author;
    std::string price;
    std::string stock;
    std::string restock;
};

struct PickupForm {
    std::string date;
    std::string time;
    std::string location;
    int revision = 0;
};

struct Checkout {
    int book_id;
    int quantity;
    int price;
    std::string key;
};

struct Snapshot {
    std::optional<Account> account;
    bool provider_exists = false;
    Date today{};
    std::vector<Book> books;
    std::vector<Order> orders;
    std::vector<Plan> plans;
};

struct State : Snapshot {
    Page page = Page::startup;
    bool reduced_motion = false;
    bool ascii = false;
    PlannerForm planner;
    BookForm add_book;
    PickupForm pickup;
    std::optional<Checkout> checkout;
    std::string catalog_search;
    std::string inventory_search;
    int catalog_book = 0;
    int inventory_book = 0;
    int editing_book = 0;
    int editing_revision = 0;
    int student_order = 0;
    int provider_order = 0;
    int pickup_order = 0;
    int quantity = 1;
    bool open_orders_only = false;
    bool pending_only = false;

    const Book* book(int id) const;
    const Order* order(int id) const;
    int available(const Book& book) const;
};

bool active(Status status);
bool has_reservation(Status status);
std::string status_name(Status status);
std::string order_ref(int id);
std::string price_label(std::int64_t centavos);
bool matches(const Book& book, const std::string& query);
std::optional<int> parse_price(std::string_view text);
std::string edit_price(int cents);
std::optional<Date> late_pickup(const std::vector<Order>& orders, int book_id, Date today, Date latest);

}
