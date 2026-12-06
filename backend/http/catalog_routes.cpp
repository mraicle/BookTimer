#include "http/catalog_routes.hpp"
#include "auth/security.hpp"
#include "catalog/books.hpp"
#include "config.hpp"
#include "http/request_support.hpp"

#include <algorithm>
#include <charconv>
#include <limits>
#include <set>

namespace booktimer {
namespace {

using namespace catalog;
using crow::HTTPMethod;
using crow::json::rvalue;
using crow::json::type;
using crow::json::wvalue;
using http::invalid;
using http::RequestError;
using http::RequestOrigin;
using http::SessionRequest;

std::string validate_text(std::string_view input, const char* field, std::size_t limit, bool required,
                          bool multiline = false) {
    auto value = auth::trim(input);
    if (value.empty() && !required) return {};
    if (multiline) {
        for (std::size_t index = 0; (index = value.find("\r\n", index)) != std::string::npos;) {
            value.erase(index, 1);
        }
    }
    auto checked = value;
    if (multiline) std::replace(checked.begin(), checked.end(), '\n', ' ');
    if (!auth::valid_profile_text(checked, limit)) {
        invalid(field, "Enter valid text within the field length limit.");
    }
    return value;
}

std::string text_field(const rvalue& body, const char* field, std::size_t limit, bool required = false,
                       bool multiline = false) {
    if (!body.has(field)) invalid(field, "This field is required.");
    const auto& value = body[field];
    if (!required && value.t() == type::Null) return {};
    if (value.t() != type::String) invalid(field, "Enter text for this field.");
    return validate_text(std::string(value.s()), field, limit, required, multiline);
}

std::int64_t integer_field(const rvalue& body, const char* field, std::int64_t maximum) {
    using crow::json::num_type;
    if (!body.has(field)) invalid(field, "This field is required.");
    const auto& value = body[field];
    if (value.t() != type::Number || (value.nt() != num_type::Signed_integer && value.nt() != num_type::Unsigned_integer)) {
        invalid(field, "Enter a whole number.");
    }
    // Crow's integer extraction saturates on overflow. Both configured maxima are below INT64_MAX.
    const auto number = value.i();
    if (number < 0 || number > maximum) invalid(field, "The whole number is outside the allowed range.");
    return number;
}

std::string restock_field(const rvalue& body) {
    if (!body.has("restockDate")) invalid("restockDate", "Supply a calendar date or null.");
    const auto& value = body["restockDate"];
    if (value.t() == type::Null) return {};
    if (value.t() != type::String) invalid("restockDate", "Use a valid YYYY-MM-DD calendar date or null.");
    const auto date = std::string(value.s());
    if (!valid_calendar_date(date)) invalid("restockDate", "Use a valid YYYY-MM-DD calendar date or null.");
    return date;
}

BookDetails book_fields_from(const rvalue& body, BookDetails details = {}) {
    if (body.has("title")) details.title = text_field(body, "title", 150, true);
    if (body.has("author")) details.author = text_field(body, "author", 120, true);
    if (body.has("priceCentavos")) details.price_centavos = integer_field(body, "priceCentavos", max_price_centavos);
    if (body.has("isbn")) details.isbn = text_field(body, "isbn", 120);
    if (body.has("publisher")) details.publisher = text_field(body, "publisher", 120);
    if (body.has("edition")) details.edition = text_field(body, "edition", 120);
    if (body.has("subject")) details.subject = text_field(body, "subject", 120);
    if (body.has("course")) details.course = text_field(body, "course", 120);
    if (body.has("yearLevel")) details.year_level = text_field(body, "yearLevel", 120);
    if (body.has("description")) details.description = text_field(body, "description", 400, false, true);
    return details;
}

std::int64_t positive_number(std::string_view text, const char* field, std::int64_t maximum) {
    std::int64_t number = 0;
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, number);
    if (parsed.ec != std::errc{} || parsed.ptr != end || number < 1 || number > maximum) {
        invalid(field, "Enter a positive whole number within the allowed range.");
    }
    return number;
}

template <typename Choice>
Choice query_choice(const crow::request& req, const char* field,
                   std::initializer_list<std::pair<std::string_view, Choice>> choices, Choice default_value) {
    const auto value = req.url_params.get(field);
    if (!value) return default_value;
    for (const auto& choice : choices) {
        if (choice.first == value) return choice.second;
    }
    invalid(field, "Choose a supported value.");
}

void validate_query_encoding(std::string_view query) {
    if (query.find('#') != std::string_view::npos) invalid("", "Use a URL-encoded query.");
    for (auto index = query.find('%'); index != std::string_view::npos; index = query.find('%', index + 3)) {
        if (query.size() - index < 3) invalid("", "Use a URL-encoded query.");
        const auto end = query.data() + index + 3;
        unsigned byte = 0;
        const auto decoded = std::from_chars(query.data() + index + 1, end, byte, 16);
        if (decoded.ec != std::errc{} || decoded.ptr != end || byte == 0) invalid("", "Use a URL-encoded query.");
    }
}

BookFilter list_filter(const crow::request& req, bool management) {
    const auto question = req.raw_url.find('?');
    if (question == std::string::npos || question + 1 == req.raw_url.size()) return {};
    validate_query_encoding(std::string_view(req.raw_url).substr(question + 1));
    static const std::set<std::string_view> allowed = {"q", "course", "subject", "yearLevel", "availability",
                                                        "archived", "sort", "page", "pageSize"};
    std::set<std::string> seen;
    for (const auto& key : req.url_params.keys()) {
        if (!allowed.count(key) || !seen.insert(key).second) {
            invalid("", "Use supported query parameters, each at most once.");
        }
    }

    const auto text_parameter = [&](const char* field, std::size_t limit) {
        const auto value = req.url_params.get(field);
        return value ? validate_text(value, field, limit, false) : std::string{};
    };
    BookFilter filter;
    filter.query = text_parameter("q", 150);
    filter.course = text_parameter("course", 120);
    filter.subject = text_parameter("subject", 120);
    filter.year_level = text_parameter("yearLevel", 120);
    filter.availability = query_choice(req, "availability", {{"all", Availability::all}, {"in-stock", Availability::in_stock},
        {"low-stock", Availability::low_stock}, {"out-of-stock", Availability::out_of_stock}}, Availability::all);
    filter.visibility = query_choice(req, "archived", {{"active", Visibility::active}, {"archived", Visibility::archived},
        {"all", Visibility::all}}, Visibility::active);
    if (!management && filter.visibility != Visibility::active) {
        throw RequestError{403, "FORBIDDEN", "Only management can list archived books."};
    }
    filter.sort = query_choice(req, "sort", {{"title", Sort::title}, {"newest", Sort::newest},
        {"price-asc", Sort::price_ascending}, {"price-desc", Sort::price_descending}}, Sort::title);
    if (const auto size = req.url_params.get("pageSize")) filter.page_size = positive_number(size, "pageSize", 100);
    if (const auto page = req.url_params.get("page")) {
        filter.page = positive_number(page, "page", std::numeric_limits<std::int64_t>::max() / filter.page_size);
    }
    return filter;
}

const char* stock_status(const Book& book) {
    if (book.archived()) return "archived";
    if (book.available() == 0) return "out-of-stock";
    return book.available() <= low_stock_threshold ? "low-stock" : "in-stock";
}

wvalue nullable(const std::string& value) {
    if (value.empty()) return nullptr;
    return value;
}

wvalue book_json(const Book& book, bool management) {
    const auto& details = book.details;
    wvalue result{{"id", book.id}, {"title", details.title}, {"author", details.author},
                  {"priceCentavos", details.price_centavos}, {"isbn", nullable(details.isbn)},
                  {"publisher", nullable(details.publisher)}, {"edition", nullable(details.edition)},
                  {"subject", nullable(details.subject)}, {"course", nullable(details.course)},
                  {"yearLevel", nullable(details.year_level)}, {"description", nullable(details.description)},
                  {"coverUrl", nullptr}, {"restockDate", nullable(book.restock_date)}, {"available", book.available()},
                  {"stockStatus", stock_status(book)}, {"archived", book.archived()},
                  {"createdAt", book.created_at}, {"updatedAt", book.updated_at}};
    if (management) {
        result["stockOnHand"] = book.stock_on_hand;
        result["reservedStock"] = book.reserved_stock;
        result["archivedAt"] = book.archived_at ? wvalue(*book.archived_at) : wvalue(nullptr);
    }
    return result;
}

[[noreturn]] void book_not_found() {
    throw RequestError{404, "NOT_FOUND", "The book was not found."};
}

Book require_book(const Database& db, std::string_view id) {
    auto book = find_book(db, positive_number(id, "id", std::numeric_limits<std::int64_t>::max()));
    if (!book) book_not_found();
    return std::move(*book);
}

template <typename Operation>
auto inventory_update(const Config& config, RequestOrigin origin, Operation operation) {
    return [&config, origin, operation](const crow::request& req, std::string id) {
        return http::checked_request(origin, req, [&] {
            SessionRequest session(config, http::protected_token(origin, req, true), auth::Access::management);
            const auto book = require_book(session.database, id);
            const auto updated = operation(req, session.database, session.account.id, book);
            session.transaction.commit();
            return http::success(book_json(updated, true));
        });
    };
}

}

void add_catalog_routes(crow::SimpleApp& app, const Config& config) {
    const RequestOrigin origin(config.port);
    CROW_ROUTE(app, "/api/books")([&config, origin](const crow::request& req) {
        return http::checked_request(origin, req, [&] {
            SessionRequest session(config, http::protected_token(origin, req), auth::Access::authenticated);
            const bool management = auth::permits(session.account, auth::Access::management);
            const auto filter = list_filter(req, management);
            const auto page = list_books(session.database, filter);
            session.transaction.commit();
            wvalue::list books;
            for (const auto& book : page.books) books.push_back(book_json(book, management));
            return http::json_response(200, wvalue{{"data", std::move(books)},
                {"pagination", wvalue{{"page", filter.page}, {"pageSize", filter.page_size}, {"total", page.total}}}});
        });
    });
    CROW_ROUTE(app, "/api/books/<string>")([&config, origin](const crow::request& req, std::string id) {
        return http::checked_request(origin, req, [&] {
            SessionRequest session(config, http::protected_token(origin, req), auth::Access::authenticated);
            const bool management = auth::permits(session.account, auth::Access::management);
            const auto book = require_book(session.database, id);
            if (book.archived() && !management && !has_student_reference(session.database, session.account.id, book.id)) {
                book_not_found();
            }
            session.transaction.commit();
            return http::success(book_json(book, management));
        });
    });
    CROW_ROUTE(app, "/api/provider/books").methods(HTTPMethod::Post)([&config, origin](const crow::request& req) {
        return http::checked_request(origin, req, [&] {
            SessionRequest session(config, http::protected_token(origin, req, true), auth::Access::management);
            const auto body = http::json_object(req, {"title", "author", "priceCentavos", "isbn", "publisher", "edition",
                "subject", "course", "yearLevel", "description", "stockOnHand", "restockDate"}, false);
            for (const auto* field : {"title", "author", "priceCentavos", "stockOnHand"}) {
                if (!body.has(field)) invalid(field, "This field is required.");
            }
            const auto details = book_fields_from(body);
            const auto stock = integer_field(body, "stockOnHand", max_stock);
            const auto date = body.has("restockDate") ? restock_field(body) : std::string{};
            const auto book = add_book(session.database, session.account.id, details, stock, date);
            session.transaction.commit();
            auto response = http::success(book_json(book, true), 201);
            response.set_header("Location", "/api/books/" + std::to_string(book.id));
            return response;
        });
    });
    CROW_ROUTE(app, "/api/provider/books/<string>").methods(HTTPMethod::Patch)(
        inventory_update(config, origin, [](const auto& req, const Database& db, auto actor, const Book& book) {
            const auto body = http::json_object(req, {"title", "author", "priceCentavos", "isbn", "publisher", "edition",
                "subject", "course", "yearLevel", "description"}, false);
            if (body.size() == 0) invalid("", "Supply at least one editable field.");
            return edit_book(db, actor, book, book_fields_from(body, book.details));
        }));
    CROW_ROUTE(app, "/api/provider/books/<string>/stock").methods(HTTPMethod::Post)(
        inventory_update(config, origin, [](const auto& req, const Database& db, auto actor, const Book& book) {
            const auto body = http::json_object(req, {"stockOnHand", "reason"}, false);
            const auto stock = integer_field(body, "stockOnHand", max_stock);
            const auto reason = text_field(body, "reason", 400, true, true);
            try {
                return adjust_stock(db, actor, book, stock, reason);
            } catch (const StockConflict&) {
                throw RequestError{409, "STOCK_BELOW_RESERVED", "Physical stock cannot be below reserved stock.", "stockOnHand"};
            }
        }));
    CROW_ROUTE(app, "/api/provider/books/<string>/restock").methods(HTTPMethod::Patch)(
        inventory_update(config, origin, [](const auto& req, const Database& db, auto actor, const Book& book) {
            const auto body = http::json_object(req, {"restockDate"}, false);
            return set_restock(db, actor, book, restock_field(body));
        }));
    CROW_ROUTE(app, "/api/provider/books/<string>/archive").methods(HTTPMethod::Post)(
        inventory_update(config, origin, [](const auto& req, const Database& db, auto actor, const Book& book) {
            const auto body = http::json_object(req, {"reason"}, false);
            return set_archived(db, actor, book, true, text_field(body, "reason", 400, true, true));
        }));
    CROW_ROUTE(app, "/api/provider/books/<string>/restore").methods(HTTPMethod::Post)(
        inventory_update(config, origin, [](const auto& req, const Database& db, auto actor, const Book& book) {
            if (!req.body.empty()) http::json_object(req, {}, false);
            return set_archived(db, actor, book, false);
        }));
}

const char* catalog_allowed_methods(std::string_view path) {
    constexpr std::string_view prefix = "/api/provider/books";
    if (path == prefix) return "POST, OPTIONS";
    if (path.substr(0, prefix.size() + 1) != "/api/provider/books/") return nullptr;
    const auto action = path.find('/', prefix.size() + 1);
    if (action == std::string_view::npos) return "PATCH, OPTIONS";
    const auto suffix = path.substr(action);
    return suffix == "/restock" ? "PATCH, OPTIONS" : "POST, OPTIONS";
}

}
