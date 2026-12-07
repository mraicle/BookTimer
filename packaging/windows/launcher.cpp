#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>
#include <shellapi.h>
#include <winhttp.h>

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr wchar_t port_text[] = L"8080";
constexpr wchar_t address[] = L"http://127.0.0.1:8080/";
constexpr INTERNET_PORT port = 8080;
constexpr DWORD finished = WAIT_OBJECT_0;
volatile LONG stop_requested = 0;

class Handle {
public:
    explicit Handle(HANDLE value) : value_(value) {}
    ~Handle() { if (value_) CloseHandle(value_); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    HANDLE get() const { return value_; }
private:
    HANDLE value_;
};

class HttpHandle {
public:
    explicit HttpHandle(HINTERNET value) : value_(value) {}
    ~HttpHandle() { if (value_) WinHttpCloseHandle(value_); }
    HttpHandle(const HttpHandle&) = delete;
    HttpHandle& operator=(const HttpHandle&) = delete;
    HINTERNET get() const { return value_; }
private:
    HINTERNET value_;
};

BOOL WINAPI handle_console(DWORD event) {
    if (event != CTRL_C_EVENT && event != CTRL_BREAK_EVENT) return FALSE;
    InterlockedExchange(&stop_requested, 1);
    return TRUE;
}

bool stopping() {
    return InterlockedCompareExchange(&stop_requested, 0, 0) != 0;
}

std::filesystem::path application_directory() {
    std::wstring executable(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
    if (!length || length == executable.size()) throw std::runtime_error("BookTimer could not find its application folder.");
    executable.resize(length);
    return std::filesystem::path(executable).parent_path();
}

void set_environment(const wchar_t* key, const wchar_t* value) {
    if (!SetEnvironmentVariableW(key, value)) throw std::runtime_error("BookTimer could not configure its local data folders.");
}

DWORD listener_process() {
    DWORD bytes = 0;
    std::vector<DWORD> table;
    for (int attempt = 0; attempt < 3; ++attempt) {
        const auto result = GetExtendedTcpTable(table.empty() ? nullptr : table.data(), &bytes, FALSE,
                                                 AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0);
        if (result == NO_ERROR && !table.empty()) {
            const auto* listeners = reinterpret_cast<const MIB_TCPTABLE_OWNER_PID*>(table.data());
            for (DWORD index = 0; index < listeners->dwNumEntries; ++index) {
                const auto& row = listeners->table[index];
                if (ntohs(static_cast<u_short>(row.dwLocalPort)) == port &&
                    (row.dwLocalAddr == htonl(INADDR_LOOPBACK) || row.dwLocalAddr == INADDR_ANY)) {
                    return row.dwOwningPid;
                }
            }
            return 0;
        }
        if (result != ERROR_INSUFFICIENT_BUFFER) break;
        table.resize((bytes + sizeof(DWORD) - 1) / sizeof(DWORD));
        bytes = static_cast<DWORD>(table.size() * sizeof(DWORD));
    }
    throw std::runtime_error("BookTimer could not check whether local port 8080 is free.");
}

bool ready() {
    const HttpHandle session(WinHttpOpen(L"BookTimer Launcher", WINHTTP_ACCESS_TYPE_NO_PROXY,
                                         WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session.get()) return false;
    WinHttpSetTimeouts(session.get(), 600, 600, 600, 600);
    const HttpHandle connection(WinHttpConnect(session.get(), L"127.0.0.1", port, 0));
    if (!connection.get()) return false;
    const HttpHandle request(WinHttpOpenRequest(connection.get(), L"GET", L"/api/ready", nullptr,
                                               WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0));
    if (!request.get()) return false;
    DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    if (!WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects))) return false;
    if (!WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.get(), nullptr)) return false;
    DWORD status = 0;
    DWORD bytes = sizeof(status);
    return WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                               WINHTTP_HEADER_NAME_BY_INDEX, &status, &bytes, WINHTTP_NO_HEADER_INDEX) && status == 200;
}

PROCESS_INFORMATION start_child(const std::filesystem::path& directory, std::wstring_view mode = {}) {
    const auto executable = directory / L"booktimer.exe";
    std::wstring command = L"\"" + executable.wstring() + L"\"";
    if (!mode.empty()) {
        command += L" ";
        command += mode;
    }
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    // The Owner command uses the attached console for hidden password entry.
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, TRUE,
                        mode.empty() ? CREATE_NEW_PROCESS_GROUP : 0, nullptr, directory.c_str(), &startup, &process)) {
        throw std::runtime_error("BookTimer could not start. Extract all files from the ZIP and try again.");
    }
    CloseHandle(process.hThread);
    return process;
}

int child_result(HANDLE process) {
    DWORD code = 1;
    if (!GetExitCodeProcess(process, &code)) return 1;
    if (code == 0) return 0;
    if (code == 0xC0000135 || code == 0xC000007B) {
        std::cerr << "A runtime library is missing or incompatible. Extract the complete Windows x64 ZIP again.\n";
    } else {
        std::cerr << "BookTimer exited with code " << code << ". Review the message above.\n";
    }
    return 1;
}

int run_command(const std::filesystem::path& directory, std::wstring_view mode) {
    const auto child = start_child(directory, mode);
    const Handle process(child.hProcess);
    WaitForSingleObject(process.get(), INFINITE);
    return child_result(process.get());
}

std::wstring console_line(const char* prompt) {
    std::cout << prompt << std::flush;
    std::wstring line(32768, L'\0');
    DWORD read = 0;
    if (!ReadConsoleW(GetStdHandle(STD_INPUT_HANDLE), line.data(), static_cast<DWORD>(line.size()), &read, nullptr) ||
        read == 0 || line[read - 1] != L'\n') {
        throw std::runtime_error("Use a local console for the Maintenance menu.");
    }
    line.resize(read - 1);
    if (!line.empty() && line.back() == L'\r') line.pop_back();
    return line;
}

int maintenance_menu(const std::filesystem::path& directory) {
    std::cout << "Stop BookTimer before maintenance. Keep backups private.\n"
                 "1  Create backup\n2  Verify backup\n3  Restore backup\n4  Recover interrupted restore\n0  Exit\n";
    const auto selection = console_line("Choose an option: ");
    if (selection == L"0") return 0;
    if (selection == L"1") return run_command(directory, L"backup");
    if (selection == L"4") {
        if (console_line("Type RECOVER to return to the previous installation data: ") != L"RECOVER") {
            std::cout << "Recovery cancelled.\n";
            return 0;
        }
        return run_command(directory, L"recover");
    }
    if (selection != L"2" && selection != L"3") throw std::runtime_error("Choose a listed maintenance option.");
    auto path = console_line("Enter the backup folder path: ");
    if (path.size() > 1 && path.front() == L'"' && path.back() == L'"') path = path.substr(1, path.size() - 2);
    if (path.empty()) throw std::runtime_error("Choose a backup folder.");
    if (selection == L"3" && console_line("Type RESTORE to replace this installation's data: ") != L"RESTORE") {
        std::cout << "Restore cancelled.\n";
        return 0;
    }
    set_environment(L"BOOKTIMER_BACKUP_SOURCE", path.c_str());
    return run_command(directory, selection == L"2" ? L"verify-backup" : L"restore");
}

int stop_server(HANDLE process, DWORD id) {
    if (WaitForSingleObject(process, 0) == finished) return child_result(process);
    std::cout << "Stopping BookTimer...\n" << std::flush;
    if (GenerateConsoleCtrlEvent(CTRL_BREAK_EVENT, id) && WaitForSingleObject(process, 8000) == finished) {
        return child_result(process);
    }
    std::cerr << "BookTimer did not stop gracefully. Closing this launcher's server process.\n";
    TerminateProcess(process, 1);
    WaitForSingleObject(process, 3000);
    return 1;
}

int serve(const std::filesystem::path& directory, bool open_browser) {
    if (listener_process()) throw std::runtime_error("Local port 8080 is already in use. Close the other application or BookTimer window, then try again.");
    if (!SetConsoleCtrlHandler(handle_console, TRUE)) throw std::runtime_error("BookTimer could not configure console shutdown.");
    const auto child = start_child(directory);
    const Handle process(child.hProcess);
    const auto deadline = GetTickCount64() + 15000;
    try {
        while (GetTickCount64() < deadline) {
            if (WaitForSingleObject(process.get(), 0) == finished) {
                if (const auto other = listener_process(); other && other != child.dwProcessId) {
                    throw std::runtime_error("Another application took local port 8080. Free the port and try again.");
                }
                if (child_result(process.get()) == 0) std::cerr << "BookTimer stopped before it became ready.\n";
                return 1;
            }
            if (stopping()) return stop_server(process.get(), child.dwProcessId);
            if (listener_process() == child.dwProcessId && ready() &&
                listener_process() == child.dwProcessId && WaitForSingleObject(process.get(), 0) == WAIT_TIMEOUT) {
                std::cout << "BookTimer is ready at http://127.0.0.1:8080/. Press Ctrl+C here to stop it.\n" << std::flush;
                if (open_browser && !stopping()) {
                    const auto opened = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", address, nullptr, nullptr, SW_SHOWNORMAL));
                    if (opened <= 32) std::cerr << "Windows could not open a browser. Open http://127.0.0.1:8080/ in your browser.\n";
                    else std::cout << "Windows accepted the default-browser launch.\n" << std::flush;
                }
                while (!stopping()) {
                    if (WaitForSingleObject(process.get(), 150) == finished) return child_result(process.get());
                }
                return stop_server(process.get(), child.dwProcessId);
            }
            Sleep(150);
        }
        throw std::runtime_error("BookTimer did not become ready. Check the messages above and try again.");
    } catch (...) {
        stop_server(process.get(), child.dwProcessId);
        throw;
    }
}

}

int main(int argc, char** argv) {
    const std::string_view option = argc == 2 ? argv[1] : "";
    const bool provision = option == "provision-owner";
    if (argc > 2 || (argc == 2 && !provision && option != "--no-browser" && option != "maintenance")) {
        std::cerr << "Use Start BookTimer.cmd, Set Up Owner.cmd, or Maintenance.cmd.\n";
        return 1;
    }
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    try {
        const auto directory = application_directory();
        if (option == "maintenance") return maintenance_menu(directory);
        const auto data = directory / L"data";
        const auto covers = data / L"covers";
        set_environment(L"BOOKTIMER_DB_PATH", (data / L"booktimer.sqlite3").c_str());
        set_environment(L"BOOKTIMER_COVER_DIR", covers.c_str());
        set_environment(L"BOOKTIMER_PORT", port_text);
        set_environment(L"BOOKTIMER_LOGIN_ATTEMPTS", nullptr);
        set_environment(L"BOOKTIMER_INVITATION_HOURS", nullptr);
        if (!provision) return serve(directory, option != "--no-browser");
        return run_command(directory, L"provision-owner");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
