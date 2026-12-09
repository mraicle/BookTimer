#pragma once

#include "animation.hpp"

#include <ftxui/dom/elements.hpp>
#include <ftxui/screen/box.hpp>

namespace ftxui { class Canvas; }

namespace booktimer {

class Artwork {
public:
    enum class Scene { book, shelf };

    ftxui::Element view(Motion& motion, AmbientClock& ambient, Motion::Clock::time_point started,
                        Scene scene, int columns, bool ascii, bool animated, bool interactive);
    void begin_frame();
    void reset(Motion& motion);
    void point_at(int x, int y);
    void click();

private:
    struct Point {
        int x;
        int y;
    };

    enum class Target { none, window, plant };

    ftxui::Box origin_{};
    ftxui::Box visible_{0, -1, 0, -1};
    std::optional<Point> pointer_;
    std::optional<Motion::Clock::time_point> bounce_;
    std::optional<Motion::Clock::time_point> shooting_star_;
    bool ascii_ = false;
    Scene scene_ = Scene::book;

    std::optional<Point> local_pointer() const;
    Target target(Point local) const;
    void draw(ftxui::Canvas& canvas, Motion& motion, double seconds, bool animated);
};

}
