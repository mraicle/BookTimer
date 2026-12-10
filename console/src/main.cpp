#include "ui.hpp"

#include <algorithm>
#include <filesystem>
#include <iostream>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace {
namespace fs = std::filesystem;

fs::path installation(const fs::path& invoked) {
#ifdef _WIN32
    std::wstring buffer(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length > 0 && length < buffer.size()) return fs::path(buffer.substr(0, length)).parent_path();
#elif defined(__linux__)
    std::error_code error;
    const auto binary = fs::read_symlink("/proc/self/exe", error);
    if (!error) return binary.parent_path();
#endif
    return fs::absolute(invoked).parent_path();
}

void usage() {
    std::cout << "BookTimer Console Edition\n"
                 "Usage: booktimer-console [--db PATH] [--setup-provider] [--demo-data]\n"
                 "                         [--demo-date YYYY-MM-DD] [--reduced-motion] [--ascii]\n"
                 "       booktimer-console --prepare-demo RUN-ID\n"
                 "       booktimer-console --open-demo RUN-ID [--reduced-motion] [--ascii]\n";
}

fs::path presentation_path(const fs::path& binary, const std::string& id) {
    const std::string_view code = id;
    const auto suffix = code.starts_with("demo-") ? code.substr(5) : "";
    if (suffix.empty() || suffix.size() > 28 || suffix.front() < '0' || suffix.front() > '9' ||
        !std::ranges::all_of(suffix, [](char ch) { return (ch >= '0' && ch <= '9') || ch == '-'; }))
        throw booktimer::StoreError("Use the demo run ID announced by Start Demo.");
    return installation(binary) / "console-data" / "presentations" / (id + ".sqlite3");
}

int prepare_demo(const fs::path& binary, const std::string& id) {
    const auto path = presentation_path(binary, id);
    booktimer::DemoPasswords passwords{booktimer::random_code(), booktimer::random_code()};
    booktimer::Store store({path, true, false, booktimer::demo_today}, &passwords);
    std::cout << "Fresh fictional demonstration " << id << "\n"
              << "Provider username: demo-provider\nProvider password: " << passwords.provider << "\n"
              << "Student username:  demo-student\nStudent password:  " << passwords.student << "\n"
              << "Reopen this run with booktimer-console.exe --open-demo " << id << "\n";
    return 0;
}

template<class Character>
int run(int argc, Character** argv) {
    const fs::path binary(argv[0]);
    if (argc == 3 && fs::path(argv[1]).string() == "--prepare-demo")
        return prepare_demo(binary, fs::path(argv[2]).string());
    booktimer::StoreOptions options;
    std::string presentation;
    bool reduced = false;
    bool ascii = false;
    for (int i = 1; i < argc; ++i) {
        const auto option = fs::path(argv[i]).string();
        if (option == "--reduced-motion") reduced = true;
        else if (option == "--ascii") ascii = true;
        else if (option == "--setup-provider") options.setup_provider = true;
        else if (option == "--demo-data") options.demo_data = true;
        else if (option == "--open-demo" && i + 1 < argc && argv[i + 1][0] != 0 && presentation.empty())
            presentation = fs::path(argv[++i]).string();
        else if (option == "--db" && i + 1 < argc && argv[i + 1][0] != 0) options.path = fs::path(argv[++i]);
        else if (option == "--demo-date" && i + 1 < argc) {
            options.demo_date = booktimer::parse_date(fs::path(argv[++i]).string());
            if (!options.demo_date) {
                std::cerr << "Enter a valid --demo-date as YYYY-MM-DD.\n";
                return 2;
            }
        } else if (option == "--help" || option == "-h") {
            usage();
            return 0;
        } else {
            std::cerr << "Invalid option or missing option value. Use --help for usage.\n";
            return 2;
        }
    }
    if (!presentation.empty()) {
        if (!options.path.empty() || options.setup_provider || options.demo_data || options.demo_date)
            throw booktimer::StoreError("Open a presentation run with --open-demo and its run ID.");
        options.path = presentation_path(binary, presentation);
        if (!fs::is_regular_file(options.path)) throw booktimer::StoreError("That presentation run does not exist.");
        options.demo_data = true;
        options.demo_date = booktimer::demo_today;
    } else if (options.path.empty())
        options.path = installation(binary) / "console-data" /
                       (options.demo_data ? "booktimer-console-demo.sqlite3" : "booktimer-console.sqlite3");
    options.path = fs::weakly_canonical(fs::absolute(options.path));
    auto terminal = ftxui::App::Fullscreen();
    terminal.TrackMouse();
    auto console = std::make_shared<booktimer::Console>(terminal, std::move(options), reduced, ascii);
    terminal.Loop(console);
    console.reset();
    return 0;
}

}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    try { return run(argc, argv); }
    catch (const booktimer::StoreError& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    catch (const std::exception&) {
        std::cerr << "BookTimer could not start. Check the database path and terminal.\n";
        return 1;
    }
}
