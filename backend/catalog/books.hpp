#pragma once

#include "database/database.hpp"

#include <optional>
#include <vector>

namespace booktimer::catalog {

inline constexpr std::int64_t low_stock_threshold = 5;
inline constexpr std::int64_t max_price_centavos = 100'000'000;
inline constexpr std::int64_t max_stock = 1'000'000;

struct BookDetails {
    std::string title;
    std::string author;
    std::int64_t price_centavos = 0;
    std::string isbn;
    std::string publisher;
    std::string edition;
    std::string subject;
    std::string course;
    std::string year_level;
    std::string description;
};

struct Book {
    std::int64_t id;
    BookDetails details;
    std::int64_t stock_on_hand;
    std::int64_t reserved_stock;
    std::string restock_date;
    std::optional<std::string> archived_at;
    std::string created_at;
    std::string updated_at;
    std::string cover_token;

    std::int64_t available() const { return stock_on_hand - reserved_stock; }
    bool archived() const { return archived_at.has_value(); }
    const char* stock_status() const;
};

enum class Visibility { active, archived, all };
enum class Availability { all, in_stock, low_stock, out_of_stock };
enum class Sort { title, newest, price_ascending, price_descending };

struct BookFilter {
    std::string query;
    std::string course;
    std::string subject;
    std::string year_level;
    Visibility visibility = Visibility::active;
    Availability availability = Availability::all;
    Sort sort = Sort::title;
    std::int64_t page = 1;
    std::int64_t page_size = 20;
};

struct BookPage {
    std::vector<Book> books;
    std::int64_t total;
};

struct StockConflict {};

BookPage list_books(const Database& db, const BookFilter& filter);
std::optional<Book> find_book(const Database& db, std::int64_t id);
bool has_student_reference(const Database& db, std::int64_t student_id, std::int64_t book_id);
std::string cover_url(const Book& book);
Book set_cover(const Database& db, std::int64_t actor, const Book& book, std::string_view token);

// The caller holds the write transaction across authorization, mutation and audit.
Book add_book(const Database& db, std::int64_t actor, const BookDetails& details,
              std::int64_t stock_on_hand, std::string_view restock_date);
Book edit_book(const Database& db, std::int64_t actor, const Book& book, const BookDetails& details);
Book adjust_stock(const Database& db, std::int64_t actor, const Book& book,
                  std::int64_t stock_on_hand, std::string_view reason);
Book set_restock(const Database& db, std::int64_t actor, const Book& book, std::string_view date);
Book set_archived(const Database& db, std::int64_t actor, const Book& book, bool archived,
                  std::string_view reason = {});

}
