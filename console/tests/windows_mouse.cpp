#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdlib>

int main(int argc, char** argv) {
    if (argc != 4) return 2;
    INPUT_RECORD event{};
    event.EventType = MOUSE_EVENT;
    auto& mouse = event.Event.MouseEvent;
    mouse.dwMousePosition.X = static_cast<SHORT>(std::atoi(argv[1]));
    mouse.dwMousePosition.Y = static_cast<SHORT>(std::atoi(argv[2]));
    const int action = std::atoi(argv[3]);
    if (action == 1) mouse.dwButtonState = FROM_LEFT_1ST_BUTTON_PRESSED;
    else if (action == 2) mouse.dwEventFlags = MOUSE_MOVED;
    else if (action != 0) {
        mouse.dwEventFlags = MOUSE_WHEELED;
        mouse.dwButtonState = static_cast<DWORD>(action > 0 ? 120 : -120) << 16;
    }
    DWORD written = 0;
    if (!WriteConsoleInputW(GetStdHandle(STD_INPUT_HANDLE), &event, 1, &written) || written != 1) return 3;
    return 0;
}
