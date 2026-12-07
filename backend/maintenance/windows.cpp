#include "maintenance/windows.hpp"
#include "auth/security.hpp"
#include "catalog/covers.hpp"
#include "database/database.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <sodium.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <iostream>
#include <set>
#include <sstream>
#include <vector>

namespace booktimer::maintenance {
namespace {

namespace fs = std::filesystem;
constexpr char database_name[] = "booktimer.sqlite3";
constexpr char pending_name[] = ".booktimer-previous-data";
constexpr char manifest_name[] = "manifest.txt";
constexpr char config_name[] = "portable-config.txt";
constexpr char config_text[] = "layout=1\naddress=127.0.0.1\nport=8080\ndatabase=data/booktimer.sqlite3\ncovers=data/covers\n";
constexpr char signature[] = "BookTimer backup";
constexpr char format[] = "format=1";

fs::path extended_path(const fs::path& path) {
    const auto native = fs::absolute(path).lexically_normal().make_preferred().wstring();
    if (native.compare(0, 4, LR"(\\?\)") == 0) return native;
    if (native.compare(0, 2, LR"(\\)") == 0) return LR"(\\?\UNC\)" + native.substr(2);
    return LR"(\\?\)" + native;
}

bool path_exists(const fs::path& path) {
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return true;
    const auto error = GetLastError();
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return false;
    throw std::runtime_error("BookTimer could not inspect a maintenance path.");
}

void require_plain(const fs::path& path, bool directory) {
    const auto attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
        bool(attributes & FILE_ATTRIBUTE_DIRECTORY) != directory) {
        throw std::runtime_error("A required maintenance file or directory is missing, inaccessible, or a link.");
    }
}

void exact_entries(const fs::path& directory, const std::set<fs::path>& expected) {
    require_plain(directory, true);
    std::set<fs::path> actual;
    for (const auto& entry : fs::directory_iterator(directory)) actual.insert(entry.path().filename());
    if (actual != expected) throw std::runtime_error("The backup contains missing or unexpected entries.");
}

std::string utc(const char* pattern) {
    SYSTEMTIME now{};
    GetSystemTime(&now);
    char timestamp[32]{};
    std::snprintf(timestamp, sizeof(timestamp), pattern, unsigned(now.wYear), unsigned(now.wMonth), unsigned(now.wDay),
                  unsigned(now.wHour), unsigned(now.wMinute), unsigned(now.wSecond));
    return timestamp;
}

std::string unique_name(std::string_view label) {
    return std::string(label) + "-" + utc("%04u%02u%02u-%02u%02u%02u") + "-" + auth::new_session_token().substr(0, 16);
}

class ScratchDirectory {
public:
    explicit ScratchDirectory(const fs::path& parent) : path(parent / unique_name(".booktimer-stage")) {
        if (!fs::create_directory(path)) throw std::runtime_error("BookTimer could not allocate maintenance staging.");
    }
    ~ScratchDirectory() {
        std::error_code error;
        fs::remove_all(path, error);
    }
    const fs::path path;
};

void write_text(const fs::path& path, std::string_view value) {
    std::ofstream file(path, std::ios::binary);
    file.exceptions(std::ios::failbit | std::ios::badbit);
    file.write(value.data(), static_cast<std::streamsize>(value.size()));
    file.close();
}

void require_standalone_database(const fs::path& path) {
    require_plain(path, false);
    std::ifstream file(path, std::ios::binary);
    file.seekg(18);
    if (file.get() != 1 || file.get() != 1) {
        throw std::runtime_error("The backup database must be self-contained without SQLite journal files.");
    }
}

std::string read_text(const fs::path& path, std::uintmax_t limit) {
    require_plain(path, false);
    const auto size = fs::file_size(path);
    if (size > limit) throw std::runtime_error("A backup metadata file is too large.");
    std::string value(static_cast<std::size_t>(size), '\0');
    std::ifstream file(path, std::ios::binary);
    if (!file.read(value.data(), static_cast<std::streamsize>(value.size()))) {
        throw std::runtime_error("BookTimer could not read backup metadata.");
    }
    return value;
}

std::string checksum(const fs::path& file) {
    require_plain(file, false);
    std::ifstream stream(file, std::ios::binary);
    if (!stream) throw std::runtime_error("BookTimer could not read a backup file.");
    crypto_hash_sha256_state state{};
    crypto_hash_sha256_init(&state);
    std::array<unsigned char, 65536> chunk{};
    while (stream.read(reinterpret_cast<char*>(chunk.data()), chunk.size()) || stream.gcount()) {
        crypto_hash_sha256_update(&state, chunk.data(), static_cast<unsigned long long>(stream.gcount()));
    }
    if (stream.bad() || !stream.eof()) throw std::runtime_error("BookTimer could not read an entire backup file.");
    std::array<unsigned char, crypto_hash_sha256_BYTES> digest{};
    crypto_hash_sha256_final(&state, digest.data());
    std::array<char, crypto_hash_sha256_BYTES * 2 + 1> hex{};
    return sodium_bin2hex(hex.data(), hex.size(), digest.data(), digest.size());
}

std::set<std::string> referenced_covers(const fs::path& file) {
    Database database(file, Database::Mode::read_only);
    database.execute("PRAGMA trusted_schema = OFF;");
    auto rows = database.prepare("SELECT DISTINCT cover_path FROM books WHERE cover_path IS NOT NULL;");
    std::set<std::string> tokens;
    while (rows.step()) {
        const auto token = rows.text(0);
        if (!auth::valid_token(token)) throw std::runtime_error("A database cover reference has an invalid identifier.");
        tokens.insert(token);
    }
    return tokens;
}

fs::path cover_file(const fs::path& data, const std::string& token) {
    const auto covers = data / "covers";
    require_plain(covers, true);
    require_plain(covers / token, true);
    const auto file = covers / token / "cover.png";
    require_plain(file, false);
    return file;
}

std::string hash_line(const fs::path& root, const fs::path& relative) {
    return checksum(root / relative) + "  " + relative.generic_string() + "\n";
}

std::string cover_hashes(const fs::path& root, const std::set<std::string>& tokens) {
    std::set<fs::path> expected;
    std::string hashes;
    for (const auto& token : tokens) {
        expected.insert(token);
        const auto file = cover_file(root / "data", token);
        exact_entries(file.parent_path(), {"cover.png"});
        const auto png = catalog::read_cover(root / "data" / "covers", token);
        if (!png) throw std::runtime_error("A referenced cover is missing or is not a supported PNG.");
        catalog::validate_stored_cover(*png);
        hashes += hash_line(root, fs::path("data") / "covers" / token / "cover.png");
    }
    exact_entries(root / "data" / "covers", expected);
    return hashes;
}

std::set<std::string> verify(const fs::path& root) {
    exact_entries(root, {"data", manifest_name, config_name});
    exact_entries(root / "data", {database_name, "covers"});
    require_plain(root / "data" / "covers", true);
    if (read_text(root / config_name, 1024) != config_text) throw std::runtime_error("This backup uses an unsupported portable layout.");
    std::istringstream metadata(read_text(root / manifest_name, 32u * 1024 * 1024));
    std::string name, version, application, schema, time;
    if (!std::getline(metadata, name) || name != signature || !std::getline(metadata, version) || version != format ||
        !std::getline(metadata, application) || application.compare(0, 12, "application=") || application.size() <= 12 ||
        application.size() > 76 || !std::getline(metadata, schema) || !std::getline(metadata, time) ||
        time.size() != 24 || time.compare(0, 4, "utc=") || time.back() != 'Z') {
        throw std::runtime_error("The backup manifest is damaged or uses an unsupported format.");
    }
    const auto db_path = fs::path("data") / database_name;
    require_standalone_database(root / db_path);
    const auto prefix = hash_line(root, db_path) + hash_line(root, config_name);
    const std::string recorded((std::istreambuf_iterator<char>(metadata)), {});
    if (recorded.compare(0, prefix.size(), prefix) != 0) throw std::runtime_error("The backup failed its SHA-256 check.");
    const auto actual_schema = validate_database_snapshot(root / db_path);
    if (schema != "schema=" + std::to_string(actual_schema)) throw std::runtime_error("The backup schema does not match its manifest.");
    const auto tokens = referenced_covers(root / db_path);
    if (recorded != prefix + cover_hashes(root, tokens)) throw std::runtime_error("A backup cover failed its SHA-256 check.");
    return tokens;
}

void copy_covers(const fs::path& source, const fs::path& target, const std::set<std::string>& tokens) {
    fs::create_directory(target / "covers");
    for (const auto& token : tokens) {
        const auto file = cover_file(source, token);
        fs::create_directory(target / "covers" / token);
        fs::copy_file(file, target / "covers" / token / "cover.png");
    }
}

fs::path make_backup(const fs::path& installation, const fs::path& backups, std::string_view label) {
    const auto data = installation / "data";
    const auto source = data / database_name;
    require_plain(data, true);
    require_plain(source, false);
    for (const auto* suffix : {"-wal", "-shm", "-journal"}) {
        const auto sidecar = data / (std::string(database_name) + suffix);
        if (path_exists(sidecar)) require_plain(sidecar, false);
    }
    ScratchDirectory staging(backups);
    fs::create_directory(staging.path / "data");
    const auto db_path = fs::path("data") / database_name;
    {
        Database live(source, Database::Mode::read_write);
        live.execute("PRAGMA trusted_schema = OFF;");
        auto snapshot = live.prepare("VACUUM INTO ?1;");
        const auto filename = (staging.path / db_path).u8string();
        snapshot.bind(1, std::string_view(reinterpret_cast<const char*>(filename.data()), filename.size()));
        snapshot.step();
    }
    {
        Database snapshot(staging.path / db_path, Database::Mode::read_write);
        auto journal = snapshot.prepare("PRAGMA journal_mode = DELETE;");
        if (!journal.step() || journal.text(0) != "delete") throw std::runtime_error("Could not make a self-contained backup database.");
    }
    const auto schema = validate_database_snapshot(staging.path / db_path);
    const auto tokens = referenced_covers(staging.path / db_path);
    copy_covers(data, staging.path / "data", tokens);
    write_text(staging.path / config_name, config_text);
    const auto manifest = std::string(signature) + "\n" + format + "\napplication=" BOOKTIMER_APPLICATION_VERSION "\nschema=" +
        std::to_string(schema) + "\nutc=" + utc("%04u-%02u-%02uT%02u:%02u:%02uZ") + "\n" +
        hash_line(staging.path, db_path) + hash_line(staging.path, config_name) + cover_hashes(staging.path, tokens);
    write_text(staging.path / manifest_name, manifest);
    const auto destination = backups / unique_name(label);
    fs::rename(staging.path, destination);
    return destination;
}

void recover(const fs::path& installation, const fs::path& backups) {
    const auto previous = installation / pending_name;
    require_plain(previous, true);
    const auto data = installation / "data";
    const auto interrupted = backups / unique_name("interrupted-data");
    const bool current_exists = path_exists(data);
    if (current_exists) {
        require_plain(data, true);
        fs::rename(data, interrupted);
    }
    try { fs::rename(previous, data); }
    catch (...) {
        std::error_code error;
        if (current_exists) fs::rename(interrupted, data, error);
        throw std::runtime_error("Recovery could not replace the data directory. The previous data is still retained.");
    }
}

void restore(const fs::path& installation, const fs::path& backups, const fs::path& backup) {
    const auto tokens = verify(backup);
    ScratchDirectory staging(backups);
    fs::create_directory(staging.path / "data");
    for (const auto& relative : {fs::path(manifest_name), fs::path(config_name), fs::path("data") / database_name}) {
        fs::copy_file(backup / relative, staging.path / relative);
    }
    copy_covers(backup / "data", staging.path / "data", tokens);
    verify(staging.path);

    const auto data = installation / "data";
    const auto previous = installation / pending_name;
    const auto preserved = backups / unique_name("original-data");
    const bool current_exists = path_exists(data);
    if (current_exists) {
        require_plain(data, true);
        if (path_exists(data / database_name)) {
            const auto recovery = make_backup(installation, backups, "recovery");
            std::cout << "Recovery backup created in backups/" << recovery.filename().string() << '\n' << std::flush;
        } else if (!fs::is_empty(data)) {
            // Fresh distributions contain one empty covers directory.
            exact_entries(data, {"covers"});
            exact_entries(data / "covers", {});
        }
        fs::rename(data, previous);
    }
    try { fs::rename(staging.path / "data", data); }
    catch (...) {
        if (current_exists) recover(installation, backups);
        throw std::runtime_error("Could not install the staged restore. The original data was retained.");
    }
    if (current_exists) {
        std::error_code error;
        fs::rename(previous, preserved, error);
        if (error) throw std::runtime_error("The restore is pending. Use Recover interrupted restore to return to the previous data.");
    }
}

}

std::filesystem::path installation_directory() {
    std::wstring executable(32768, L'\0');
    const auto size = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
    if (!size || size >= executable.size()) throw std::runtime_error("BookTimer could not find the installation directory.");
    executable.resize(size);
    return fs::path(executable).parent_path();
}

bool uses_installation_database(const fs::path& installation, const fs::path& database) {
    const auto expected = fs::weakly_canonical(installation / "data" / database_name).wstring();
    const auto actual = fs::weakly_canonical(database).wstring();
    return CompareStringOrdinal(expected.c_str(), -1, actual.c_str(), -1, TRUE) == CSTR_EQUAL;
}

bool restore_pending(const fs::path& installation) { return path_exists(installation / pending_name); }

InstallationLock::InstallationLock(const fs::path& installation) {
    handle_ = CreateFileW(extended_path(installation / ".booktimer.lock").c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                          OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle_ == INVALID_HANDLE_VALUE) {
        if (GetLastError() == ERROR_SHARING_VIOLATION) {
            throw std::runtime_error("This BookTimer installation is busy. Stop the server or finish maintenance first.");
        }
        throw std::runtime_error("BookTimer could not lock this installation. Check folder permissions.");
    }
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(handle_, &info) || (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
        CloseHandle(handle_);
        throw std::runtime_error("BookTimer could not use the installation lock.");
    }
}

InstallationLock::~InstallationLock() { CloseHandle(handle_); }

bool command(std::string_view mode) {
    return mode == "backup" || mode == "verify-backup" || mode == "restore" || mode == "recover";
}

void run(const fs::path& root, std::string_view mode) {
    const auto installation = extended_path(root);
    const auto backups = installation / "backups";
    if (restore_pending(installation) && mode != "recover" && mode != "verify-backup") {
        throw std::runtime_error("An interrupted restore must be recovered before continuing.");
    }
    fs::create_directory(backups);
    require_plain(backups, true);
    if (mode == "backup") {
        const auto backup = make_backup(installation, backups, "backup");
        std::cout << "Backup created and checked in backups/" << backup.filename().string() << '\n';
    } else if (mode == "recover") {
        recover(installation, backups);
        std::cout << "Previous installation data recovered.\n";
    } else {
        const auto* input = _wgetenv(L"BOOKTIMER_BACKUP_SOURCE");
        if (!input || !*input) throw std::runtime_error("Choose a backup folder.");
        const auto backup = extended_path(input);
        if (mode == "verify-backup") {
            verify(backup);
            std::cout << "Backup checks passed.\n";
        } else {
            restore(installation, backups, backup);
            std::cout << "Restore complete. Start BookTimer to open the restored data.\n";
        }
    }
}

}
