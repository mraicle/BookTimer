#pragma once

#include "schedule.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace booktimer {

enum class Page { startup, roles, settings, home, planner, books, student_orders,
                  overview, inventory, provider_orders, pickups };
enum class Status { pending, confirmed, ready, completed, cancelled, rejected };

struct Book {
    int id;
    std::string title;
    std::string author;
    std::string subject;
    int price;
    int stock;
    std::optional<Date> restock;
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
};

struct Plan {
    int book_id;
    Date deadline;
    int study_days;
    int extension_days;
};

struct PlannerForm {
    int book_id = 1;
    std::string deadline = "2026-12-22";
    std::string study = "7";
    std::string extension = "0";
};

struct BookForm {
    std::string title;
    std::string author;
    std::string price;
    std::string stock;
};

struct PickupForm {
    std::string date;
    std::string time;
    std::string location;
};

struct State {
    State();

    Page page = Page::startup;
    bool reduced_motion = false;
    bool ascii = false;
    std::vector<Book> books;
    std::vector<Order> orders;
    std::vector<Plan> plans;
    PlannerForm planner;
    BookForm add_book;
    PickupForm pickup;
    std::string catalog_search;
    std::string inventory_search;
    int catalog_book = 1;
    int inventory_book = 1;
    int student_order = 0;
    int provider_order = 0;
    int pickup_order = 0;
    int quantity = 1;
    bool open_orders_only = false;
    bool pending_only = false;

    const Book* book(int id) const;
    const Order* order(int id) const;
    int reserved(int book_id) const;
    int available(const Book& book) const;
    void save_plan(Plan plan);
    std::string place_order(int book_id, int copies);
    std::string adjust_stock(int book_id, int change);
    std::string create_book();
    std::string change_order(int id, Status status);
    std::string schedule_pickup(int id);
};

bool active(Status status);
bool has_reservation(Status status);
std::string status_name(Status status);
std::string order_ref(int id);
std::string price_label(std::int64_t centavos);
bool matches(const Book& book, const std::string& query);

}
