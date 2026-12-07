#include "catalog/books.hpp"
#include "auth/security.hpp"
#include "notifications/notifications.hpp"

#include <tuple>

namespace booktimer::catalog {
namespace {

constexpr char columns[] = "id, title, author, price_centavos, isbn, publisher, edition, subject, course, year_level, description, "
                           "stock_on_hand, reserved_stock, restock_date, archived_at, created_at, updated_at, archived_at IS NOT NULL, cover_path";
constexpr char base_filter[] = " FROM books WHERE "
    "(?1 = '' OR instr(lower(title), lower(?1)) > 0 OR instr(lower(author), lower(?1)) > 0 "
    "OR instr(lower(coalesce(subject, '')), lower(?1)) > 0) "
    "AND (?2 = '' OR course = ?2 COLLATE NOCASE) AND (?3 = '' OR subject = ?3 COLLATE NOCASE) "
    "AND (?4 = '' OR year_level = ?4 COLLATE NOCASE)";

Book read_book(const Statement& row) {
    std::optional<std::string> archived_at;
    if (row.integer(17)) archived_at = row.text(14);
    return {row.integer(0),
            {row.text(1), row.text(2), row.integer(3), row.text(4), row.text(5), row.text(6),
             row.text(7), row.text(8), row.text(9), row.text(10)},
            row.integer(11), row.integer(12), row.text(13), std::move(archived_at), row.text(15), row.text(16), row.text(18)};
}

Book saved_book(const Database& db, std::int64_t id) {
    auto book = find_book(db, id);
    if (!book) throw std::runtime_error("Could not load catalog record");
    return std::move(*book);
}

void bind_details(Statement& statement, const BookDetails& details) {
    statement.bind(1, details.title);
    statement.bind(2, details.author);
    statement.bind(3, details.price_centavos);
    statement.bind(4, details.isbn);
    statement.bind(5, details.publisher);
    statement.bind(6, details.edition);
    statement.bind(7, details.subject);
    statement.bind(8, details.course);
    statement.bind(9, details.year_level);
    statement.bind(10, details.description);
}

auto metadata(const BookDetails& details) {
    return std::tie(details.title, details.author, details.isbn, details.publisher, details.edition,
                    details.subject, details.course, details.year_level, details.description);
}

std::int64_t record(const Database& db, std::int64_t id, std::int64_t actor, std::string_view event,
            std::int64_t stock_delta, std::string_view reason, std::string_view details) {
    auto insert = db.prepare("INSERT INTO inventory_history(book_id, actor_user_id, event_type, stock_delta, "
                             "reserved_delta, reason, details_json, created_at) VALUES "
                             "(?1, ?2, ?3, ?4, 0, NULLIF(?5,''), NULLIF(?6,''), strftime('%Y-%m-%dT%H:%M:%fZ','now')) RETURNING id;");
    insert.bind(1, id);
    insert.bind(2, actor);
    insert.bind(3, event);
    insert.bind(4, stock_delta);
    insert.bind(5, reason);
    insert.bind(6, details);
    if (!insert.step()) throw std::runtime_error("Could not record inventory audit");
    const auto history = insert.integer(0);
    insert.step();
    return history;
}

const char* order_clause(Sort sort) {
    switch (sort) {
        case Sort::title: return " ORDER BY title COLLATE NOCASE, id";
        case Sort::newest: return " ORDER BY julianday(created_at) DESC, id DESC";
        case Sort::price_ascending: return " ORDER BY price_centavos, id";
        case Sort::price_descending: return " ORDER BY price_centavos DESC, id";
    }
    throw std::logic_error("Unknown catalog sort");
}

}

const char* Book::stock_status() const {
    if (archived()) return "archived";
    if (available() == 0) return "out-of-stock";
    return available() <= low_stock_threshold ? "low-stock" : "in-stock";
}

std::string cover_url(const Book& book) {
    if (!auth::valid_token(book.cover_token)) return {};
    return "/api/books/" + std::to_string(book.id) + "/cover/" + book.cover_token;
}

Book set_cover(const Database& db, std::int64_t actor, const Book& book, std::string_view token) {
    if (book.cover_token == token) return book;
    auto update = db.prepare("UPDATE books SET cover_path = NULLIF(?1,''), updated_at = strftime('%Y-%m-%dT%H:%M:%fZ','now') WHERE id = ?2;");
    update.bind(1, token);
    update.bind(2, book.id);
    update.step();
    record(db, book.id, actor, "ADJUST", 0, {}, token.empty() ? "{\"kind\":\"cover_removed\"}" : "{\"kind\":\"cover_saved\"}");
    return saved_book(db, book.id);
}

BookPage list_books(const Database& db, const BookFilter& filter) {
    std::string where = base_filter;
    if (filter.visibility == Visibility::active) where += " AND archived_at IS NULL";
    if (filter.visibility == Visibility::archived) where += " AND archived_at IS NOT NULL";
    const bool low = filter.availability == Availability::low_stock;
    if (filter.availability != Availability::all) where += " AND archived_at IS NULL";
    if (filter.availability == Availability::in_stock) where += " AND stock_on_hand > reserved_stock";
    if (filter.availability == Availability::out_of_stock) where += " AND stock_on_hand = reserved_stock";
    if (low) where += " AND stock_on_hand - reserved_stock BETWEEN 1 AND ?5";

    const auto bind_filters = [&](Statement& statement) {
        statement.bind(1, filter.query);
        statement.bind(2, filter.course);
        statement.bind(3, filter.subject);
        statement.bind(4, filter.year_level);
        if (low) statement.bind(5, low_stock_threshold);
    };

    auto count = db.prepare(("SELECT count(*)" + where).c_str());
    bind_filters(count);
    if (!count.step()) throw std::runtime_error("Could not count catalog records");
    BookPage result{{}, count.integer(0)};
    auto rows = db.prepare((std::string("SELECT ") + columns + where + order_clause(filter.sort) + " LIMIT ?6 OFFSET ?7").c_str());
    bind_filters(rows);
    rows.bind(6, filter.page_size);
    rows.bind(7, (filter.page - 1) * filter.page_size);
    while (rows.step()) result.books.push_back(read_book(rows));
    return result;
}

std::optional<Book> find_book(const Database& db, std::int64_t id) {
    auto query = db.prepare((std::string("SELECT ") + columns + " FROM books WHERE id = ?1;").c_str());
    query.bind(1, id);
    if (!query.step()) return std::nullopt;
    return read_book(query);
}

bool has_student_reference(const Database& db, std::int64_t student_id, std::int64_t book_id) {
    auto query = db.prepare("SELECT 1 WHERE EXISTS (SELECT 1 FROM study_plans WHERE student_id = ?1 AND book_id = ?2) "
                            "OR EXISTS (SELECT 1 FROM orders JOIN order_items ON order_items.order_id = orders.id "
                            "WHERE orders.student_id = ?1 AND order_items.book_id = ?2);");
    query.bind(1, student_id);
    query.bind(2, book_id);
    return query.step();
}

Book add_book(const Database& db, std::int64_t actor, const BookDetails& details,
              std::int64_t stock_on_hand, std::string_view restock_date) {
    auto insert = db.prepare("INSERT INTO books(title, author, price_centavos, isbn, publisher, edition, subject, course, "
                             "year_level, description, stock_on_hand, restock_date, created_at, updated_at) VALUES "
                             "(?1, ?2, ?3, NULLIF(?4,''), NULLIF(?5,''), NULLIF(?6,''), NULLIF(?7,''), NULLIF(?8,''), "
                             "NULLIF(?9,''), NULLIF(?10,''), ?11, NULLIF(?12,''), "
                             "strftime('%Y-%m-%dT%H:%M:%fZ','now'), strftime('%Y-%m-%dT%H:%M:%fZ','now')) RETURNING id;");
    bind_details(insert, details);
    insert.bind(11, stock_on_hand);
    insert.bind(12, restock_date);
    if (!insert.step()) throw std::runtime_error("Could not create catalog record");
    const auto id = insert.integer(0);
    insert.step();
    record(db, id, actor, "ADD", stock_on_hand, {}, {});
    return saved_book(db, id);
}

Book edit_book(const Database& db, std::int64_t actor, const Book& book, const BookDetails& details) {
    const bool price_changed = details.price_centavos != book.details.price_centavos;
    const bool metadata_changed = metadata(details) != metadata(book.details);
    if (!price_changed && !metadata_changed) return book;

    auto update = db.prepare("UPDATE books SET title = ?1, author = ?2, price_centavos = ?3, isbn = NULLIF(?4,''), "
                             "publisher = NULLIF(?5,''), edition = NULLIF(?6,''), subject = NULLIF(?7,''), course = NULLIF(?8,''), "
                             "year_level = NULLIF(?9,''), description = NULLIF(?10,''), "
                             "updated_at = strftime('%Y-%m-%dT%H:%M:%fZ','now') WHERE id = ?11;");
    bind_details(update, details);
    update.bind(11, book.id);
    update.step();
    if (price_changed) {
        record(db, book.id, actor, "PRICE_UPDATE", 0, {}, "{\"oldPriceCentavos\":" + std::to_string(book.details.price_centavos) +
               ",\"newPriceCentavos\":" + std::to_string(details.price_centavos) + "}");
    }
    if (metadata_changed) record(db, book.id, actor, "ADJUST", 0, {}, "{\"kind\":\"metadata\"}");
    return saved_book(db, book.id);
}

Book adjust_stock(const Database& db, std::int64_t actor, const Book& book,
                  std::int64_t stock_on_hand, std::string_view reason) {
    if (stock_on_hand < book.reserved_stock) throw StockConflict{};
    if (stock_on_hand == book.stock_on_hand) return book;
    auto update = db.prepare("UPDATE books SET stock_on_hand = ?1, updated_at = strftime('%Y-%m-%dT%H:%M:%fZ','now') "
                             "WHERE id = ?2 AND reserved_stock <= ?1 RETURNING id;");
    update.bind(1, stock_on_hand);
    update.bind(2, book.id);
    if (!update.step()) throw StockConflict{};
    update.step();
    const auto history = record(db, book.id, actor, "ADJUST", stock_on_hand - book.stock_on_hand, reason,
           "{\"kind\":\"stock\",\"oldStockOnHand\":" + std::to_string(book.stock_on_hand) +
               ",\"newStockOnHand\":" + std::to_string(stock_on_hand) + "}");
    notifications::inventory_event(db, history, book.id, book.available(), stock_on_hand - book.reserved_stock, book.archived());
    return saved_book(db, book.id);
}

Book set_restock(const Database& db, std::int64_t actor, const Book& book, std::string_view date) {
    if (date == book.restock_date) return book;
    auto update = db.prepare("UPDATE books SET restock_date = NULLIF(?1,''), updated_at = strftime('%Y-%m-%dT%H:%M:%fZ','now') WHERE id = ?2;");
    update.bind(1, date);
    update.bind(2, book.id);
    update.step();
    record(db, book.id, actor, "RESTOCK_UPDATE", 0, {}, {});
    return saved_book(db, book.id);
}

Book set_archived(const Database& db, std::int64_t actor, const Book& book, bool archived, std::string_view reason) {
    if (archived == book.archived()) return book;
    auto update = db.prepare("UPDATE books SET archived_at = CASE WHEN ?1 THEN strftime('%Y-%m-%dT%H:%M:%fZ','now') ELSE NULL END, "
                             "updated_at = strftime('%Y-%m-%dT%H:%M:%fZ','now') WHERE id = ?2;");
    update.bind(1, static_cast<std::int64_t>(archived));
    update.bind(2, book.id);
    update.step();
    record(db, book.id, actor, archived ? "ARCHIVE" : "RESTORE", 0, reason, {});
    return saved_book(db, book.id);
}

}
