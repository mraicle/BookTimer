#pragma once

#include "state.hpp"

#include <filesystem>
#include <memory>
#include <stdexcept>

struct sqlite3;

namespace booktimer {

struct StoreOptions {
    std::filesystem::path path;
    bool demo_data = false;
    bool setup_provider = false;
    std::optional<Date> demo_date;
};

struct DemoPasswords {
    std::string provider;
    std::string student;
};

std::string random_code();

class StoreError : public std::runtime_error {
public:
    explicit StoreError(const char* message, bool retry = false) : std::runtime_error(message), retry(retry) {}
    bool retry;
};

// One Store belongs to one worker thread and one signed-in account.
class Store {
public:
    explicit Store(StoreOptions options, const DemoPasswords* presentation = nullptr);
    ~Store();
    int data_version();
    Date today() const;
    Snapshot snapshot();

    void register_student(std::string username, std::string name, std::string_view password);
    void create_provider(std::string username, std::string name, std::string_view password);
    void sign_in(std::string username, std::string_view password);
    void sign_out();
    int save_book(int id, int revision, const BookForm& form);
    void adjust_stock(int id, int delta);
    int save_plan(const Plan& plan);
    void remove_plan(int book_id, int revision);
    int place_order(int book_id, int copies, int quoted_price, std::string_view request_key);
    void change_order(int id, int revision, Status target);
    void schedule_pickup(int id, const PickupForm& form);

private:
    struct Close { void operator()(sqlite3* db) const; };
    StoreOptions options_;
    std::unique_ptr<sqlite3, Close> db_;
    std::optional<Account> account_;
    int login_failures_ = 0;
    std::chrono::steady_clock::time_point login_retry_{};

    void require(Role role);
    void create_account(std::string username, std::string name, std::string_view password, Role role);
};

}
