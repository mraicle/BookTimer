#include "store.hpp"
#include "schema.hpp"

#include <sodium.h>
#include <sqlite3.h>

#include <algorithm>
#include <array>
#include <fstream>
#include <utility>

namespace booktimer {
namespace {

constexpr int console_id = 0x42544332; // BTC2
constexpr int schema_version = 2;
constexpr int max_stock = 999;

static_assert(static_cast<int>(Status::pending) == 0 && static_cast<int>(Status::confirmed) == 1 &&
              static_cast<int>(Status::ready) == 2 && static_cast<int>(Status::rejected) == 5);

void check(int code) {
    if (code == SQLITE_OK || code == SQLITE_DONE || code == SQLITE_ROW) return;
    if (code == SQLITE_BUSY || code == SQLITE_LOCKED)
        throw StoreError("The console database is busy. Please try again.", true);
    if (code == SQLITE_NOTADB || code == SQLITE_CORRUPT)
        throw StoreError("This file is not a readable Console Edition database.");
    throw StoreError("The console database operation failed. Check file access and free space.");
}

void execute(sqlite3* db, const char* sql) { check(sqlite3_exec(db, sql, nullptr, nullptr, nullptr)); }

class Statement {
public:
    Statement(sqlite3* db, const char* sql) { check(sqlite3_prepare_v2(db, sql, -1, &stmt_, nullptr)); }
    ~Statement() { sqlite3_finalize(stmt_); }
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;

    void bind(int column, std::int64_t value) { check(sqlite3_bind_int64(stmt_, column, value)); }
    void bind(int column, std::string_view value) {
        check(sqlite3_bind_text(stmt_, column, value.empty() ? "" : value.data(),
                               static_cast<int>(value.size()), SQLITE_TRANSIENT));
    }
    void date(int column, std::optional<Date> value) {
        if (value) bind(column, iso_date(*value));
        else check(sqlite3_bind_null(stmt_, column));
    }
    bool row() {
        const int code = sqlite3_step(stmt_);
        check(code);
        return code == SQLITE_ROW;
    }
    int number(int column) const { return sqlite3_column_int(stmt_, column); }
    std::int64_t amount(int column) const { return sqlite3_column_int64(stmt_, column); }
    bool empty(int column) const { return sqlite3_column_type(stmt_, column) == SQLITE_NULL; }
    std::string text(int column) const {
        const auto* value = reinterpret_cast<const char*>(sqlite3_column_text(stmt_, column));
        return value ? std::string(value, sqlite3_column_bytes(stmt_, column)) : std::string{};
    }

private:
    sqlite3_stmt* stmt_ = nullptr;
};

class Transaction {
public:
    Transaction(sqlite3* db, bool write) : db_(db) { execute(db_, write ? "BEGIN IMMEDIATE" : "BEGIN"); }
    ~Transaction() { if (!committed_) sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr); }
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;
    void commit() { execute(db_, "COMMIT"); committed_ = true; }
private:
    sqlite3* db_;
    bool committed_ = false;
};

int scalar(sqlite3* db, const char* sql) {
    Statement statement(db, sql);
    if (!statement.row()) throw StoreError("The console database returned an unexpected result.");
    return statement.number(0);
}

bool provider_exists(sqlite3* db) {
    return scalar(db, "SELECT EXISTS(SELECT 1 FROM accounts WHERE role = 'provider')") != 0;
}

int identity(sqlite3* db) {
    const int id = scalar(db, "PRAGMA application_id");
    const int version = scalar(db, "PRAGMA user_version");
    if (id == console_id && version >= 1 && version <= schema_version) return version;
    if (id == 0 && version == 0 && scalar(db, "SELECT count(*) FROM sqlite_schema") == 0) return 0;
    throw StoreError("Choose a Console Edition database. This file belongs to another app or schema version.");
}

void check_demo_mode(sqlite3* db, bool demo) {
    if ((scalar(db, "SELECT demo FROM console_settings WHERE id = 1") != 0) != demo)
        throw StoreError("Use a separate database for demo data, and pass --demo-data to reopen it.");
}

bool printable(std::string_view value) {
    return std::ranges::none_of(value, [](unsigned char ch) { return ch < 32 || ch == 127; });
}

std::string normalize(std::string name) {
    if (name.size() < 3 || name.size() > 32) return {};
    for (char& ch : name) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' || ch == '.'))
            return {};
    }
    return name;
}

std::string trim(const std::string& value) {
    const auto start = value.find_first_not_of(' ');
    return start == std::string::npos ? "" : value.substr(start, value.find_last_not_of(' ') - start + 1);
}

bool valid_text(const std::string& text, std::size_t limit) {
    return !text.empty() && text.size() <= limit && printable(text);
}

Date stored_date(const std::string& value) {
    const auto date = parse_date(value);
    if (!date) throw StoreError("A stored date is invalid. Check the console database.");
    return *date;
}

void seed_books(sqlite3* db, Date today) {
    execute(db, "INSERT INTO books(title, author, subject, price, stock) VALUES "
                "('The Geometry of Rain','Mira Solano','Mathematics / proofs',34500,8),"
                "('Atlas of Quiet Systems','Lea Vergel','Computer science / systems',39500,6),"
                "('Notes from the Lantern Lab','Emil Pascual','Physics / experiments',28000,0),"
                "('A Field Guide to Small Ideas','Lina Cortez','Research / writing',32000,0),"
                "('Paper Cities','Nico Estrella','Architecture / urban studies',45000,3)");
    Statement restock(db, "UPDATE books SET restock = ? WHERE id = 3");
    restock.date(1, std::min(last_input_date, today + std::chrono::days{2}));
    restock.row();
}

using PasswordHash = std::array<char, crypto_pwhash_STRBYTES>;

PasswordHash hash_password(std::string_view password) {
    PasswordHash hash{};
    if (crypto_pwhash_str_alg(hash.data(), password.data(), password.size(), crypto_pwhash_OPSLIMIT_INTERACTIVE,
                              crypto_pwhash_MEMLIMIT_INTERACTIVE, crypto_pwhash_ALG_ARGON2ID13) != 0)
        throw StoreError("Password hashing could not finish. Try again.");
    return hash;
}

void insert_account(sqlite3* db, std::string_view user, std::string_view name, Role role, const PasswordHash& hash) {
    Statement insert(db, "INSERT INTO accounts(username,name,role,password_hash) VALUES(?,?,?,?)");
    insert.bind(1, user);
    insert.bind(2, name);
    insert.bind(3, role == Role::student ? "student" : "provider");
    insert.bind(4, hash.data());
    insert.row();
}

void seed_presentation(sqlite3* db, const PasswordHash& provider, const PasswordHash& student) {
    insert_account(db, "demo-provider", "Fictional Engineering Desk", Role::provider, provider);
    insert_account(db, "demo-student", "Fictional Engineering Student", Role::student, student);
    // This seed runs only inside the transaction for a brand-new presentation database.
    execute(db, R"sql(
        INSERT INTO books(id,title,author,subject,price,stock,restock) VALUES
        (1,'Electrical Circuits Workshop','Fictional Author A','Electrical engineering',34500,6,NULL),
        (2,'Engineering Materials Lab','Fictional Author B','Materials engineering',39500,8,NULL),
        (3,'Thermodynamics Problem Set','Fictional Author C','Mechanical engineering',28000,0,'2026-12-12'),
        (4,'Structural Analysis Notes','Fictional Author D','Civil engineering',32000,0,NULL);
        INSERT INTO plans(student_id,book_id,deadline,study_days,extension_days) VALUES
        (2,1,'2026-12-17',7,0),(2,2,'2026-12-22',7,2),
        (2,3,'2026-12-22',7,0),(2,4,'2026-12-22',7,0);
        INSERT INTO orders(id,student_id,book_id,title,author,quantity,unit_price,status)
        SELECT 1,2,id,title,author,1,price,1 FROM books WHERE id=1;
        INSERT INTO pickups(order_id,date,time,location) VALUES(1,'2026-12-13','15:30','Fictional Engineering Desk');
    )sql");
}

Book read_book(Statement& row) {
    Book book{row.number(0), row.text(1), row.text(2), row.text(3), row.number(4), row.number(5), {},
              row.number(7), row.number(8)};
    if (!row.empty(6)) book.restock = stored_date(row.text(6));
    return book;
}

Book find_book(sqlite3* db, int id) {
    Statement row(db, "SELECT id,title,author,subject,price,stock,restock,reserved,revision FROM inventory WHERE id = ?");
    row.bind(1, id);
    if (!row.row()) throw StoreError("Choose a title from the catalog.");
    return read_book(row);
}

struct StoredOrder {
    int student;
    int book;
    int quantity;
    int price;
    Status status;
    bool pickup;
};

StoredOrder find_order(sqlite3* db, int id, int revision, std::optional<int> owner) {
    Statement row(db, "SELECT student_id,book_id,quantity,unit_price,status,"
                      "EXISTS(SELECT 1 FROM pickups WHERE order_id=orders.id),revision FROM orders WHERE id=?");
    row.bind(1, id);
    if (!row.row() || (owner && row.number(0) != *owner)) throw StoreError("Order is unavailable.");
    if (row.number(6) != revision) throw StoreError("That order changed. Review its latest details and try again.");
    return {row.number(0), row.number(1), row.number(2), row.number(3), static_cast<Status>(row.number(4)),
            row.number(5) != 0};
}

}

std::string random_code() {
    if (sodium_init() < 0) throw StoreError("Password security could not initialize.");
    std::array<unsigned char, 16> random{};
    std::array<char, 33> hex{};
    randombytes_buf(random.data(), random.size());
    sodium_bin2hex(hex.data(), hex.size(), random.data(), random.size());
    return hex.data();
}

void Store::Close::operator()(sqlite3* db) const { sqlite3_close(db); }

Store::Store(StoreOptions options, const DemoPasswords* presentation) : options_(std::move(options)) {
    if (sodium_init() < 0) throw StoreError("Password security could not initialize.");
    if (presentation && (!options_.demo_data || options_.demo_date != demo_today))
        throw StoreError("Presentation setup requires its isolated demo database and date.");
    auto filename = options_.path.filename().u8string();
    for (char8_t& ch : filename) if (ch >= u8'A' && ch <= u8'Z') ch = static_cast<char8_t>(ch - u8'A' + u8'a');
    if (filename == u8"booktimer.sqlite3") throw StoreError("Choose a separate database file for Console Edition.");
    if (!options_.path.is_absolute() || options_.path.filename().empty())
        throw StoreError("Choose an absolute Console Edition database path.");
    {
        // Reject even a renamed Web Edition file before SQLite can open its journal sidecars.
        std::ifstream existing(options_.path, std::ios::binary);
        std::array<char, 4> tag{};
        if (existing.seekg(68).read(tag.data(), tag.size()) && tag == std::array{'B', 'K', 'T', 'M'})
            throw StoreError("Choose a separate database file for Console Edition.");
    }
    std::error_code path_error;
    std::filesystem::create_directories(options_.path.parent_path(), path_error);
    if (path_error) throw StoreError("Cannot create the Console Edition data folder.");
    const auto path = options_.path.u8string();
    sqlite3* opened = nullptr;
    const int opened_status = sqlite3_open_v2(reinterpret_cast<const char*>(path.c_str()), &opened,
                                              SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
    db_.reset(opened);
    check(opened_status);
    check(sqlite3_busy_timeout(db_.get(), 240));
    execute(db_.get(), "PRAGMA foreign_keys = ON");
    int version;
    {
        // Inspect the database identity consistently before taking a writer lock.
        Transaction read(db_.get(), false);
        version = identity(db_.get());
        if (presentation && version != 0) throw StoreError("That demo already exists. Start a fresh demonstration.");
        if (version != 0) check_demo_mode(db_.get(), options_.demo_data);
        read.commit();
    }
    if (version != schema_version) {
        PasswordHash provider{}, student{};
        if (presentation) {
            provider = hash_password(presentation->provider);
            student = hash_password(presentation->student);
        }
        Transaction init(db_.get(), true);
        version = identity(db_.get());
        if (presentation && version != 0) throw StoreError("That demo already exists. Start a fresh demonstration.");
        if (version == 0) {
            execute(db_.get(), console_schema);
            Statement marker(db_.get(), "INSERT INTO console_settings VALUES(1,?)");
            marker.bind(1, options_.demo_data ? 1 : 0);
            marker.row();
            if (presentation) seed_presentation(db_.get(), provider, student);
            else if (options_.demo_data) seed_books(db_.get(), today());
            const auto tag = "PRAGMA application_id = " + std::to_string(console_id);
            execute(db_.get(), tag.c_str());
        } else {
            check_demo_mode(db_.get(), options_.demo_data);
        }
        if (version < 2) {
            execute(db_.get(), console_schema_c3);
            const auto tag = "PRAGMA user_version = " + std::to_string(schema_version);
            execute(db_.get(), tag.c_str());
        }
        init.commit();
    }
    // A filesystem without WAL support may retain its journal mode.
    execute(db_.get(), "PRAGMA journal_mode = WAL");
}

Store::~Store() = default;

int Store::data_version() { return scalar(db_.get(), "PRAGMA data_version"); }
Date Store::today() const { return options_.demo_date.value_or(manila_date(std::chrono::system_clock::now())); }

Snapshot Store::snapshot() {
    Transaction read(db_.get(), false);
    Snapshot snapshot;
    snapshot.account = account_;
    snapshot.today = today();
    snapshot.provider_exists = provider_exists(db_.get());
    if (!account_) {
        read.commit();
        return snapshot;
    }
    {
        Statement books(db_.get(), "SELECT id,title,author,subject,price,stock,restock,reserved,revision FROM inventory ORDER BY id");
        while (books.row()) snapshot.books.push_back(read_book(books));
    }
    {
        Statement orders(db_.get(), "SELECT o.id,o.book_id,o.title,o.quantity,o.unit_price,o.status,"
                         "p.date,p.time,p.location,o.note,a.name,o.author,o.revision,m.amount "
                         "FROM orders o JOIN accounts a ON a.id=o.student_id "
                         "LEFT JOIN pickups p ON p.order_id=o.id LEFT JOIN payments m ON m.order_id=o.id "
                         "WHERE ?=1 OR o.student_id=? ORDER BY o.id DESC");
        orders.bind(1, account_->role == Role::provider ? 1 : 0);
        orders.bind(2, account_->id);
        while (orders.row()) {
            Order order{orders.number(0), orders.number(1), orders.text(2), orders.number(3), orders.number(4),
                        static_cast<Status>(orders.number(5)), {}, orders.text(9), orders.text(10), orders.text(11),
                        orders.number(12), {}};
            if (!orders.empty(6)) order.pickup = Pickup{stored_date(orders.text(6)), orders.text(7), orders.text(8)};
            if (!orders.empty(13)) order.paid = orders.amount(13);
            snapshot.orders.push_back(std::move(order));
        }
    }
    if (account_->role == Role::student) {
        Statement plans(db_.get(), "SELECT book_id,deadline,study_days,extension_days,revision FROM plans "
                                   "WHERE student_id=? AND removed=0 ORDER BY book_id");
        plans.bind(1, account_->id);
        while (plans.row()) snapshot.plans.push_back({plans.number(0), stored_date(plans.text(1)), plans.number(2),
                                                      plans.number(3), plans.number(4)});
    }
    read.commit();
    return snapshot;
}

void Store::require(Role role) {
    if (!account_ || account_->role != role) throw StoreError("Your account cannot perform this action.");
    Statement actor(db_.get(), "SELECT role FROM accounts WHERE id=?");
    actor.bind(1, account_->id);
    if (!actor.row() || actor.text(0) != (role == Role::student ? "student" : "provider"))
        throw StoreError("Your account cannot perform this action.");
}

void Store::create_account(std::string username, std::string name, std::string_view password, Role role) {
    if (account_) throw StoreError("Sign out before creating an account.");
    if (role == Role::provider && (!options_.setup_provider || provider_exists(db_.get())))
        throw StoreError("Provider setup is unavailable. Use --setup-provider for first-run setup.");
    username = normalize(std::move(username));
    name = trim(name);
    if (username.empty()) throw StoreError("Use 3–32 letters, digits, dots, hyphens or underscores for the username.");
    if (!valid_text(name, 80)) throw StoreError("Enter a name of up to 80 bytes.");
    if (password.size() < 15 || password.size() > 128 || !printable(password))
        throw StoreError("Use a password of 15–128 bytes without control characters.");
    const auto hash = hash_password(password);
    Transaction write(db_.get(), true);
    if (role == Role::provider && provider_exists(db_.get())) throw StoreError("A Provider account already exists.");
    Statement existing(db_.get(), "SELECT 1 FROM accounts WHERE username=?");
    existing.bind(1, username);
    if (existing.row()) throw StoreError("That username is already registered.");
    insert_account(db_.get(), username, name, role, hash);
    write.commit();
}

void Store::register_student(std::string username, std::string name, std::string_view password) {
    create_account(std::move(username), std::move(name), password, Role::student);
}

void Store::create_provider(std::string username, std::string name, std::string_view password) {
    create_account(std::move(username), std::move(name), password, Role::provider);
}

void Store::sign_in(std::string username, std::string_view password) {
    if (account_) throw StoreError("Sign out before using another account.");
    const auto now = std::chrono::steady_clock::now();
    if (now < login_retry_) throw StoreError("Too many attempts. Wait a few seconds and try again.");
    std::string hash;
    std::optional<Account> found;
    {
        Statement row(db_.get(), "SELECT id,username,name,role,password_hash FROM accounts WHERE username=?");
        row.bind(1, normalize(std::move(username)));
        if (row.row()) {
            found = Account{row.number(0), row.text(1), row.text(2), row.text(3) == "provider" ? Role::provider : Role::student};
            hash = row.text(4);
        }
    }
    if (!found || password.empty() || password.size() > 128 ||
        crypto_pwhash_str_verify(hash.c_str(), password.data(), password.size()) != 0) {
        if (++login_failures_ >= 4) {
            login_retry_ = std::chrono::steady_clock::now() + std::chrono::seconds{3};
            login_failures_ = 0;
        }
        throw StoreError("Username or password is incorrect.");
    }
    login_failures_ = 0;
    account_ = std::move(found);
}

void Store::sign_out() { account_.reset(); }

int Store::save_book(int id, int revision, const BookForm& form) {
    const auto title = trim(form.title);
    const auto author = trim(form.author);
    const auto price = parse_price(trim(form.price));
    const auto stock = whole_number(trim(form.stock), max_stock);
    const auto estimate = trim(form.restock);
    const auto restock = parse_date(estimate);
    Transaction write(db_.get(), true);
    require(Role::provider);
    if (!valid_text(title, 90) || !valid_text(author, 72)) throw StoreError("Enter a title and an author.");
    if (!price) throw StoreError("Enter a PHP price such as 295.50.");
    if (!stock) throw StoreError("Enter 0 to 999 copies.");
    if (!estimate.empty() && !restock) throw StoreError("Enter a restock date as YYYY-MM-DD or leave it blank.");
    if (id) {
        const auto book = find_book(db_.get(), id);
        if (book.revision != revision) throw StoreError("This book changed. Your draft is intact. Reload the book to edit the latest version.");
        if (*stock < book.reserved) throw StoreError("Stock cannot go below reserved copies.");
    }
    Statement save(db_.get(), id ? "UPDATE books SET title=?,author=?,price=?,stock=?,restock=?,revision=revision+1 WHERE id=?"
                                : "INSERT INTO books(title,author,price,stock,restock) VALUES(?,?,?,?,?)");
    save.bind(1, title);
    save.bind(2, author);
    save.bind(3, *price);
    save.bind(4, *stock);
    save.date(5, restock);
    if (id) save.bind(6, id);
    save.row();
    if (!id) id = static_cast<int>(sqlite3_last_insert_rowid(db_.get()));
    write.commit();
    return id;
}

void Store::adjust_stock(int id, int delta) {
    Transaction write(db_.get(), true);
    require(Role::provider);
    if (delta != -1 && delta != 1) throw StoreError("Choose a stock adjustment of one copy.");
    const auto book = find_book(db_.get(), id);
    if (book.stock + delta < book.reserved) throw StoreError("Stock cannot go below reserved copies.");
    if (book.stock + delta > max_stock) throw StoreError("The stock limit is 999 copies.");
    Statement save(db_.get(), "UPDATE books SET stock=stock+?,revision=revision+1 WHERE id=?");
    save.bind(1, delta);
    save.bind(2, id);
    save.row();
    write.commit();
}

int Store::save_plan(const Plan& plan) {
    Transaction write(db_.get(), true);
    require(Role::student);
    if (!parse_date(iso_date(plan.deadline)) || plan.study_days < 0 || plan.study_days > max_plan_days ||
        plan.extension_days < 0 || plan.extension_days > max_plan_days) throw StoreError("Check the plan date and day counts.");
    find_book(db_.get(), plan.book_id);
    const char* sql = plan.revision == 0 ?
        "INSERT INTO plans(deadline,study_days,extension_days,student_id,book_id) VALUES(?,?,?,?,?) "
        "ON CONFLICT(student_id,book_id) DO UPDATE SET deadline=excluded.deadline,study_days=excluded.study_days,"
        "extension_days=excluded.extension_days,revision=plans.revision+1,removed=0 WHERE plans.removed=1 RETURNING revision" :
        "UPDATE plans SET deadline=?,study_days=?,extension_days=?,revision=revision+1 "
        "WHERE student_id=? AND book_id=? AND revision=? AND removed=0 RETURNING revision";
    Statement save(db_.get(), sql);
    save.date(1, plan.deadline);
    save.bind(2, plan.study_days);
    save.bind(3, plan.extension_days);
    save.bind(4, account_->id);
    save.bind(5, plan.book_id);
    if (plan.revision) save.bind(6, plan.revision);
    if (!save.row()) throw StoreError("That plan changed. Reload the saved plan before editing.");
    const int revision = save.number(0);
    save.row();
    write.commit();
    return revision;
}

void Store::remove_plan(int book_id, int revision) {
    Transaction write(db_.get(), true);
    require(Role::student);
    Statement remove(db_.get(), "UPDATE plans SET removed=1,revision=revision+1 "
                                "WHERE student_id=? AND book_id=? AND revision=? AND removed=0");
    remove.bind(1, account_->id);
    remove.bind(2, book_id);
    remove.bind(3, revision);
    remove.row();
    if (!sqlite3_changes(db_.get())) throw StoreError("That saved plan is unavailable or has changed.");
    write.commit();
}

int Store::place_order(int book_id, int copies, int quoted_price, std::string_view request_key) {
    Transaction write(db_.get(), true);
    require(Role::student);
    if (request_key.size() != 32 || !std::ranges::all_of(request_key, [](char ch) {
        return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
    })) throw StoreError("Open the checkout again to get a valid submission.");
    {
        Statement previous(db_.get(), "SELECT o.id,o.book_id,o.quantity,o.unit_price FROM order_submissions s "
                                      "JOIN orders o ON o.id=s.order_id WHERE s.student_id=? AND s.request_key=?");
        previous.bind(1, account_->id);
        previous.bind(2, request_key);
        if (previous.row()) {
            if (previous.number(1) != book_id || previous.number(2) != copies || previous.number(3) != quoted_price)
                throw StoreError("This checkout was already used. Review the order before placing another.");
            return previous.number(0);
        }
    }
    const auto book = find_book(db_.get(), book_id);
    if (quoted_price != book.price) throw StoreError("The price changed. Review the current price and place the order again.");
    if (copies < 1 || copies > book.stock - book.reserved) throw StoreError("That quantity is no longer available.");
    Statement insert(db_.get(), "INSERT INTO orders(student_id,book_id,title,author,quantity,unit_price) VALUES(?,?,?,?,?,?)");
    insert.bind(1, account_->id);
    insert.bind(2, book_id);
    insert.bind(3, book.title);
    insert.bind(4, book.author);
    insert.bind(5, copies);
    insert.bind(6, book.price);
    insert.row();
    const int id = static_cast<int>(sqlite3_last_insert_rowid(db_.get()));
    Statement submission(db_.get(), "INSERT INTO order_submissions(student_id,request_key,order_id) VALUES(?,?,?)");
    submission.bind(1, account_->id);
    submission.bind(2, request_key);
    submission.bind(3, id);
    submission.row();
    write.commit();
    return id;
}

void Store::change_order(int id, int revision, Status target) {
    Transaction write(db_.get(), true);
    const bool cancelling = target == Status::cancelled;
    require(cancelling ? Role::student : Role::provider);
    const auto order = find_order(db_.get(), id, revision, cancelling ? std::optional{account_->id} : std::nullopt);
    std::string_view note;
    switch (target) {
        case Status::confirmed: {
            if (order.status != Status::pending) throw StoreError("Only pending orders can be confirmed.");
            const auto book = find_book(db_.get(), order.book);
            if (book.stock - book.reserved < order.quantity) throw StoreError("There are not enough available copies.");
            break;
        }
        case Status::rejected:
            if (order.status != Status::pending) throw StoreError("Only pending orders can be rejected.");
            note = "Declined by the provider.";
            break;
        case Status::cancelled:
            if (order.status != Status::pending && order.status != Status::confirmed)
                throw StoreError("This order can no longer be cancelled.");
            note = "Cancelled by the student.";
            break;
        case Status::ready:
            if (order.status != Status::confirmed || !order.pickup)
                throw StoreError("Confirm the order and assign a pickup first.");
            break;
        case Status::completed: {
            if (order.status != Status::ready || !order.pickup) throw StoreError("Only ready pickups can be completed.");
            const auto book = find_book(db_.get(), order.book);
            if (book.stock < book.reserved) throw StoreError("Stock is inconsistent. Check the inventory before completing.");
            Statement stock(db_.get(), "UPDATE books SET stock=stock-?,revision=revision+1 WHERE id=?");
            stock.bind(1, order.quantity);
            stock.bind(2, order.book);
            stock.row();
            Statement pay(db_.get(), "INSERT INTO payments(order_id,provider_id,amount) VALUES(?,?,?)");
            pay.bind(1, id);
            pay.bind(2, account_->id);
            pay.bind(3, std::int64_t{order.quantity} * order.price);
            pay.row();
            break;
        }
        default: throw StoreError("Order status change is unavailable.");
    }
    Statement set(db_.get(), "UPDATE orders SET status=?,note=?,revision=revision+1 WHERE id=?");
    set.bind(1, static_cast<int>(target));
    set.bind(2, note);
    set.bind(3, id);
    set.row();
    write.commit();
}

void Store::schedule_pickup(int id, const PickupForm& form) {
    Transaction write(db_.get(), true);
    require(Role::provider);
    const auto order = find_order(db_.get(), id, form.revision, {});
    if (!has_reservation(order.status)) throw StoreError("Select a confirmed or ready order.");
    const auto date = parse_date(form.date);
    const auto instant = std::chrono::system_clock::now();
    const Date reference = options_.demo_date.value_or(manila_date(instant));
    if (!date || *date < reference) throw StoreError("Enter a valid pickup date on or after the displayed Manila date.");
    const std::string_view time = form.time;
    const auto hour = time.size() == 5 ? whole_number(time.substr(0, 2), 23) : std::nullopt;
    const auto minute = time.size() == 5 ? whole_number(time.substr(3, 2), 59) : std::nullopt;
    if (!hour || !minute || time[2] != ':')
        throw StoreError("Enter a 24-hour time as HH:MM.");
    if (!options_.demo_date && *date == reference) {
        using namespace std::chrono;
        const auto pickup_time = *date + hours{*hour} + minutes{*minute};
        if (pickup_time < floor<minutes>(instant + hours{8})) throw StoreError("Choose a pickup time that has not passed.");
    }
    const auto place = trim(form.location);
    if (!valid_text(place, 80)) throw StoreError("Enter a pickup location.");
    Statement pickup(db_.get(), "INSERT INTO pickups(order_id,date,time,location) VALUES(?,?,?,?) "
                                 "ON CONFLICT(order_id) DO UPDATE SET date=excluded.date,time=excluded.time,location=excluded.location");
    pickup.bind(1, id);
    pickup.date(2, date);
    pickup.bind(3, time);
    pickup.bind(4, place);
    pickup.row();
    Statement order_update(db_.get(), "UPDATE orders SET revision=revision+1 WHERE id=?");
    order_update.bind(1, id);
    order_update.row();
    write.commit();
}

}
