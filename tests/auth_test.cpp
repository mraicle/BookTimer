#include "auth/accounts.hpp"
#include "auth/security.hpp"

#include <sodium.h>

#include <array>
#include <chrono>
#include <future>
#include <iostream>

namespace {
void expect(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
}

int main() {
    using namespace booktimer;
    using namespace booktimer::auth;
    using Clock = std::chrono::steady_clock;
    constexpr std::string_view password = u8"Fictional phrase with spaces and π";
    const auto directory = std::filesystem::current_path() /
        ("auth-test-" + std::to_string(Clock::now().time_since_epoch().count()));
    const auto path = directory / "isolated.sqlite3";
    bool created = false;
    int result = 0;
    try {
        initialize_security();
        expect(!valid_password("short password", true), "Short password accepted");
        expect(valid_password(password, true) && valid_password(std::string(64, 'x'), true), "Supported password rejected");
        expect(!valid_password(std::string(257, 'x'), true) && !valid_password("long test password\n", true), "Invalid password accepted");
        expect(normalize_email(" Sample@EXAMPLE.TEST ") == "sample@example.test", "Email canonicalization failed");

        const auto hash_start = Clock::now();
        const auto first = password_hash(password);
        const auto second = password_hash(password);
        const auto third = password_hash(password);
        const auto hash_end = Clock::now();
        expect(first.find("$argon2id$v=19$m=65536,t=2,p=1$") == 0 && first != second && second != third,
               "Wrong encoding, cost, or salt");
        const auto verify_start = Clock::now();
        expect(verify_password(first, password) && !verify_password(first, "Incorrect fictional phrase") && verify_password(second, password),
               "Password verification failed");
        const auto verify_end = Clock::now();
        expect(!needs_rehash(first), "Current password unexpectedly requires rehashing");
        std::array<char, crypto_pwhash_STRBYTES> previous{};
        expect(crypto_pwhash_str_alg(previous.data(), password.data(), password.size(), 2, 19 * 1024,
                                     crypto_pwhash_ALG_ARGON2ID13) == 0 && needs_rehash(previous.data()), "Rehash detection failed");
        std::cout << "libsodium " << sodium_version_string() << " Argon2id mean (3 samples): hash "
                  << std::chrono::duration<double, std::milli>(hash_end - hash_start).count() / 3 << " ms, verify "
                  << std::chrono::duration<double, std::milli>(verify_end - verify_start).count() / 3 << " ms\n";

        const auto token = new_session_token();
        const auto csrf = csrf_token(token);
        expect(valid_token(token) && token != new_session_token() && token_digest(token) != token && csrf != token_digest(token),
               "Session token or digest shape is wrong");
        expect(csrf_matches(csrf, token) && !csrf_matches(csrf, new_session_token()), "CSRF validation failed");

        created = std::filesystem::create_directory(directory);
        expect(created, "Could not isolate test database");
        initialize_database(path);
        const auto create_owner = [&](const char* email) {
            Database db(path, Database::Mode::read_write);
            return provision_owner(db, email, "Fictional Owner", password);
        };
        auto first_owner = std::async(std::launch::async, create_owner, "owner-one@example.test");
        auto second_owner = std::async(std::launch::async, create_owner, "owner-two@example.test");
        expect(first_owner.get() != second_owner.get(), "Exactly one atomic Owner provisioning must succeed");
        expect(!create_owner("owner-three@example.test"), "Repeated Owner provisioning succeeded");
        {
            Database db(path, Database::Mode::read_only);
            auto audit_row = db.prepare("SELECT event_type, role, password_hash FROM security_audit JOIN users ON users.id = security_audit.user_id;");
            expect(audit_row.step() && audit_row.text(0) == "INITIAL_OWNER_PROVISIONED" && audit_row.text(1) == "owner" &&
                   verify_password(audit_row.text(2), password) && !audit_row.step(), "Provisioning audit or account record is wrong");
        }
        std::cout << "Password policy, salts, verification, rehash detection, token separation and Owner provisioning passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        result = 1;
    }
    if (created) {
        std::error_code ignored;
        for (const auto* file : {"isolated.sqlite3", "isolated.sqlite3-wal", "isolated.sqlite3-shm", "isolated.sqlite3-journal"}) {
            std::filesystem::remove(directory / file, ignored);
        }
        std::filesystem::remove(directory, ignored);
    }
    return result;
}
