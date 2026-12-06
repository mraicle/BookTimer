#include "auth/provision.hpp"
#include "auth/accounts.hpp"
#include "auth/security.hpp"
#include "config.hpp"

#include <sodium.h>

#include <array>
#include <iostream>

#ifdef _WIN32
#include <windows.h>
#else
#include <termios.h>
#include <unistd.h>
#endif

namespace booktimer {
namespace {

class ConsoleMode {
public:
    explicit ConsoleMode(bool secret) {
#ifdef _WIN32
        input_ = GetStdHandle(STD_INPUT_HANDLE);
        if (!GetConsoleMode(input_, &original_) ||
            (secret && !SetConsoleMode(input_, (original_ | ENABLE_LINE_INPUT | ENABLE_PROCESSED_INPUT) & ~ENABLE_ECHO_INPUT))) {
            throw std::runtime_error("A local interactive console is required");
        }
#else
        if (tcgetattr(STDIN_FILENO, &original_) != 0) throw std::runtime_error("A local interactive terminal is required");
        auto mode = original_;
        mode.c_lflag &= ~ECHO;
        if (secret && tcsetattr(STDIN_FILENO, TCSAFLUSH, &mode) != 0) throw std::runtime_error("Could not hide console input");
#endif
    }

    ~ConsoleMode() {
#ifdef _WIN32
        SetConsoleMode(input_, original_);
#else
        tcsetattr(STDIN_FILENO, TCSANOW, &original_);
#endif
    }

    std::string read() const {
#ifdef _WIN32
        struct Buffer {
            std::array<wchar_t, 2048> characters{};
            ~Buffer() { sodium_memzero(characters.data(), sizeof(characters)); }
        } buffer;
        DWORD length = 0;
        if (!ReadConsoleW(input_, buffer.characters.data(), buffer.characters.size(), &length, nullptr) ||
            length == 0 || buffer.characters[length - 1] != L'\n') throw std::runtime_error("Could not read complete console input");
        --length;
        if (length > 0 && buffer.characters[length - 1] == L'\r') --length;
        if (length == 0) return {};
        const auto count = static_cast<int>(length);
        const int bytes = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, buffer.characters.data(), count, nullptr, 0, nullptr, nullptr);
        if (bytes <= 0) throw std::runtime_error("Invalid console text");
        std::string result(bytes, '\0');
        if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, buffer.characters.data(), count, result.data(), bytes, nullptr, nullptr) != bytes) {
            sodium_memzero(result.data(), result.size());
            throw std::runtime_error("Invalid console text");
        }
        return result;
#else
        std::string result;
        if (!std::getline(std::cin, result) || result.size() > 4096) {
            sodium_memzero(result.data(), result.size());
            throw std::runtime_error("Could not read complete terminal input");
        }
        return result;
#endif
    }

private:
#ifdef _WIN32
    HANDLE input_{};
    DWORD original_{};
#else
    termios original_{};
#endif
};

std::string prompt(const char* label, bool secret = false) {
    ConsoleMode console(secret);
    std::cout << label << std::flush;
    auto value = console.read();
    if (secret) std::cout << '\n';
    return value;
}

struct Secret {
    std::string value;
    ~Secret() { sodium_memzero(value.data(), value.size()); }
};

}

int provision_initial_owner(const Config& config) {
    try {
        Database db(config.database_path, Database::Mode::read_write);
        if (db.prepare("SELECT 1 FROM users WHERE role = 'owner' LIMIT 1;").step()) {
            std::cerr << "An Owner already exists. Initial provisioning is closed.\n";
            return 1;
        }
        const auto email = auth::normalize_email(prompt("Owner email: "));
        const auto name = auth::trim(prompt("Owner name: "));
        if (email.empty() || !auth::valid_profile_text(name, 120)) {
            std::cerr << "Enter a valid email and name.\n";
            return 1;
        }
        const Secret password{prompt("Password (15 to 256 characters): ", true)};
        const Secret confirmation{prompt("Confirm password: ", true)};
        if (!auth::valid_password(password.value, true) || password.value.size() != confirmation.value.size() ||
            sodium_memcmp(password.value.data(), confirmation.value.data(), password.value.size()) != 0) {
            std::cerr << "Passwords must match and contain 15 to 256 characters of valid text.\n";
            return 1;
        }
        if (!auth::provision_owner(db, email, name, password.value)) {
            std::cerr << "An Owner already exists. Initial provisioning is closed.\n";
            return 1;
        }
        std::cout << "Initial Owner provisioned.\n";
        return 0;
    } catch (const SQLiteError& error) {
        if (error.code() == SQLITE_CONSTRAINT_UNIQUE) std::cerr << "The email is already in use.\n";
        else std::cerr << "Owner provisioning failed. Check the BookTimer database.\n";
    } catch (const std::exception&) {
        std::cerr << "Owner provisioning failed. Run the command in a local interactive console.\n";
    }
    return 1;
}

}
