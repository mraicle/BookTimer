#include "ui.hpp"

#include <iostream>
#include <memory>
#include <string_view>

int main(int argc, char* argv[]) {
    bool reduced = false;
    bool ascii = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view option = argv[i];
        if (option == "--reduced-motion") reduced = true;
        else if (option == "--ascii") ascii = true;
        else if (option == "--help" || option == "-h") {
            std::cout << "BookTimer Console Edition\n"
                         "Usage: booktimer-console [--reduced-motion] [--ascii]\n";
            return 0;
        } else {
            std::cerr << "Unknown option: " << option << "\nUse --help for usage.\n";
            return 2;
        }
    }
    auto terminal = ftxui::App::Fullscreen();
    terminal.TrackMouse();
    auto console = std::make_shared<booktimer::Console>(terminal, reduced, ascii);
    terminal.Loop(console);
}
