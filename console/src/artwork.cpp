#include "artwork.hpp"

#include "ui.hpp"

#include <ftxui/dom/canvas.hpp>
#include <ftxui/dom/node.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <utility>

namespace booktimer {
using namespace ftxui;
using namespace std::chrono_literals;

namespace {

constexpr int art_columns = 42;
constexpr int art_rows = 12;
constexpr int ascii_columns = 29;
constexpr int ascii_rows = 5;
constexpr double pi = std::numbers::pi_v<double>;

struct Star {
    int x;
    int y;
    double period;
    double offset;
    const char* hover_track;
};

// Pixel positions are unchanged. Each star reaches its brightest point on its own cycle.
constexpr std::array stars{
    Star{6, 5, 4.1, 0.6, "star-1"}, Star{12, 8, 5.3, 2.8, "star-2"},
    Star{20, 6, 6.4, 1.3, "star-3"}, Star{35, 7, 4.7, 3.7, "star-4"},
    Star{9, 11, 6.9, 4.1, "star-5"}, Star{34, 4, 5.7, 2.0, "star-6"},
    Star{22, 10, 7.6, 5.4, "star-7"}
};
constexpr const char* plant_track = "plant-hover";

double twinkle(const Star& star, double seconds) {
    const double wave = (1 + std::cos((seconds + star.offset) * 2 * pi / star.period)) / 2;
    return wave * wave * wave * wave;
}

// Keep the origin for local coordinates even when the viewport clips several
// rows of the artwork. Only the visible rectangle can receive mouse events.
class ArtworkLayout : public Node {
public:
    ArtworkLayout(Element view, int columns, int rows, std::function<void(Box, Box)> locate)
        : Node(Elements{std::move(view)}), columns_(columns), rows_(rows), locate_(std::move(locate)) {}

    void ComputeRequirement() override {
        Node::ComputeRequirement();
        requirement_ = children_[0]->requirement();
    }

    void SetBox(Box box) override {
        box.x_max = std::min(box.x_max, box.x_min + columns_ - 1);
        box.y_max = std::min(box.y_max, box.y_min + rows_ - 1);
        Node::SetBox(box);
        children_[0]->SetBox(box);
    }

    void Render(Screen& screen) override {
        const Box visible = Box::Intersection(box_, screen.stencil);
        locate_(box_, visible);
        if (!visible.IsEmpty()) Node::Render(screen);
    }

private:
    int columns_;
    int rows_;
    std::function<void(Box, Box)> locate_;
};

}

Element Artwork::view(Motion& motion, AmbientClock& ambient, Motion::Clock::time_point started,
                      Scene scene, int columns, bool ascii, bool animated, bool interactive) {
    ascii_ = ascii;
    scene_ = scene;
    const int width = ascii ? ascii_columns : std::min(art_columns, columns);
    const int height = ascii ? ascii_rows : art_rows;
    auto image = canvas(width * 2, height * 4, [this, &motion, started, animated](Canvas& art) {
        draw(art, motion, animated ? motion.elapsed(started) / 1000.0 : 0.0, animated);
        if (motion.running()) animation::RequestAnimationFrame();
    });
    auto locate = [this, &ambient, interactive](Box origin, Box visible) {
        origin_ = origin;
        if (interactive) visible_ = visible;
        ambient.enable(interactive && !visible.IsEmpty());
    };
    return std::make_shared<ArtworkLayout>(std::move(image), width, height, std::move(locate)) | hcenter;
}

void Artwork::begin_frame() {
    visible_ = {0, -1, 0, -1};
}

void Artwork::reset(Motion& motion) {
    begin_frame();
    pointer_.reset();
    bounce_.reset();
    shooting_star_.reset();
    motion.reset(plant_track);
    for (const auto& star : stars) motion.reset(star.hover_track);
}

void Artwork::point_at(int x, int y) {
    pointer_ = Point{x, y};
}

std::optional<Artwork::Point> Artwork::local_pointer() const {
    if (!pointer_ || !visible_.Contain(pointer_->x, pointer_->y)) return {};
    return Point{pointer_->x - origin_.x_min, pointer_->y - origin_.y_min};
}

Artwork::Target Artwork::target(Point local) const {
    if (ascii_) {
        if (scene_ == Scene::shelf && Box{25, 28, 1, 4}.Contain(local.x, local.y)) return Target::plant;
        return Box{5, 24, 0, 0}.Contain(local.x, local.y) ? Target::window : Target::none;
    }
    // One terminal cell represents two vertical artwork pixels. The leaf
    // bounds include their sway and lift, while the pot occupies fewer columns.
    if (scene_ == Scene::shelf && (Box{32, 40, 4, 6}.Contain(local.x, local.y) ||
                                   Box{35, 38, 7, 8}.Contain(local.x, local.y)))
        return Target::plant;
    return Box{2, 39, 1, 6}.Contain(local.x, local.y) ? Target::window : Target::none;
}

void Artwork::click() {
    const auto local = local_pointer();
    if (!local) return;
    const auto hit = target(*local);
    if (hit == Target::plant && !bounce_) bounce_ = Motion::Clock::now();
    if (hit == Target::window && !shooting_star_) shooting_star_ = Motion::Clock::now();
}

void Artwork::draw(Canvas& canvas, Motion& motion, double seconds, bool animated) {
    const auto local = local_pointer();
    const auto hit = local ? target(*local) : Target::none;
    const double hover = animated ? motion.slide(plant_track, hit == Target::plant ? 1.0 : 0.0, 290, 0) : 0;
    const double bounce = animated ? motion.progress(bounce_, 650ms) : 1;
    const double remaining = 1 - bounce;
    const double sway = std::sin(seconds * 1.9) * (0.7 + 1.05 * hover) +
                        2.0 * std::sin(4 * pi * bounce) * remaining * remaining;
    const int bend = static_cast<int>(std::lround(std::clamp(sway, -2.0, 2.0)));
    const int lift = static_cast<int>(std::lround(3.6 * std::sin(pi * bounce) * remaining));
    const double flight = animated ? motion.progress(shooting_star_, 840ms) : 1;
    const double trail_light = std::clamp(std::min(flight, 1 - flight) * 9, 0.0, 1.0);

    if (ascii_) {
        std::array<std::string, ascii_rows> rows;
        if (scene_ == Scene::book) {
            rows = {"       .       *       .     ", "         ___     ___         ",
                    "       /    |   |    \\       ", "      /_____|___|_____\\      ",
                    "       -----     -----       "};
        } else {
            rows = {"      .       *       .      ", "      __   ___        __     ",
                    "     |  | |   |  __  |__|    ", "     |__|_|___|_|__|_|__|    ",
                    "     ====================    "};
            const int hop = lift > 0 ? 1 : 0;
            rows[2 - hop][25] = bend < 0 ? '<' : '\\';
            rows[2 - hop][26] = '|';
            rows[2 - hop][bend > 0 ? 28 : 27] = '/';
            rows[3 - hop][26] = '|';
            rows[4 - hop].replace(25, 3, "[_]");
        }
        const int first_star = scene_ == Scene::book ? 7 : 6;
        for (int i = 0; i < 3; ++i) {
            const int x = first_star + i * 8;
            const bool over = hit == Target::window && std::abs(local->x - x) <= 1;
            const double glow = animated ? motion.slide(stars[i].hover_track, over ? 1.0 : 0.0, 230, 0) : 0;
            if (glow > 0.42) rows[0][x] = '+';
            else if (animated && twinkle(stars[i], seconds) > 0.74) rows[0][x] = '*';
        }
        if (trail_light > 0.14) {
            const int head = 24 - static_cast<int>(std::lround(19 * flight));
            rows[0].replace(head, 4, "<---");
        }
        constexpr std::array book_colors{gold, pale_rose, cream, cream, muted};
        constexpr std::array shelf_colors{gold, cream, pale_rose, cream, muted};
        for (int y = 0; y < ascii_rows; ++y) {
            for (int x = 0; x < ascii_columns; ++x) {
                Cell cell;
                cell.character = rows[y][x];
                const Ink ink = scene_ == Scene::shelf && y > 0 && x >= 25 ? sage :
                                scene_ == Scene::book ? book_colors[y] : shelf_colors[y];
                cell.foreground_color = pigment(ink);
                cell.background_color = pigment(midnight);
                cell.bold = y == 0;
                canvas.DrawCell(x * 2, y * 4, cell);
            }
        }
        return;
    }

    std::array<std::array<Ink, art_columns>, art_rows * 2> pixels{};
    const Ink night{33, 29, 44}, sky{46, 37, 60}, wood{64, 43, 58}, room{41, 32, 47};
    const auto rect = [&pixels](int x, int y, int w, int h, Ink ink) {
        for (int yy = y; yy < y + h; ++yy) {
            for (int xx = x; xx < x + w; ++xx) pixels[yy][xx] = ink;
        }
    };
    rect(0, 0, art_columns, art_rows * 2, room);
    rect(1, 1, 40, 18, night);
    rect(2, 2, 38, 15, sky);
    rect(3, 3, 36, 10, night);
    rect(3, 13, 36, 1, border);
    if (trail_light > 0) {
        const int head = 33 - static_cast<int>(std::lround(25 * flight));
        for (int tail = 5; tail >= 0; --tail) {
            const int x = head + tail;
            const int y = 4 + static_cast<int>(std::lround((33 - x) * 0.24));
            const double light = trail_light * (1 - tail / 6.0);
            pixels[y][x] = blend(night, tail == 0 ? cream : gold, light);
        }
    }
    rect(17, 2, 1, 15, wood);
    rect(30, 2, 1, 15, wood);
    const double pulse = (std::sin(seconds * 1.7) + 1) / 2;
    rect(28, 4, 1, 5, blend(gold, cream, pulse * 0.25));
    rect(25, 5, 3, 3, gold);
    rect(26, 4, 2, 2, gold);
    rect(26, 8, 2, 2, gold);
    rect(26, 4, 2, 2, night);
    for (const auto& star : stars) {
        const bool over = hit == Target::window && local->y == star.y / 2 && std::abs(local->x - star.x) <= 1;
        const double glow = animated ? motion.slide(star.hover_track, over ? 1.0 : 0.0, 230, 0) : 0;
        const double brightness = 0.26 + 0.68 * twinkle(star, seconds);
        if (glow > 0) {
            for (const int dx : {-1, 1}) {
                auto& neighbor = pixels[star.y][star.x + dx];
                neighbor = blend(neighbor, gold, glow * 0.38);
            }
            auto& neighbor = pixels[star.y + (star.y % 2 == 0 ? 1 : -1)][star.x];
            neighbor = blend(neighbor, gold, glow * 0.33);
        }
        const Ink idle = blend(border, gold, brightness);
        rect(star.x, star.y, 1, 1, blend(idle, cream, glow));
    }
    rect(1, 17, 40, 1, muted);
    rect(1, 18, 40, 2, wood);
    rect(1, 20, 40, 1, border);
    if (scene_ == Scene::book) {
        rect(8, 15, 25, 3, rose);
        rect(10, 13, 10, 4, cream);
        rect(21, 13, 10, 4, gold);
        rect(12, 12, 7, 1, cream);
        rect(22, 12, 7, 1, gold);
        rect(20, 14, 1, 4, border);
        rect(11, 14, 7, 1, muted);
        rect(12, 16, 6, 1, muted);
        rect(23, 14, 7, 1, {174, 127, 100});
        rect(23, 16, 4, 1, {174, 127, 100});
        rect(28, 17, 1, 3, rose);
    } else {
        rect(5, 10, 3, 7, rose);
        rect(8, 11, 3, 6, gold);
        rect(11, 8, 4, 9, {134, 105, 151});
        rect(15, 12, 3, 5, sage);
        rect(6, 12, 1, 1, cream);
        rect(12, 10, 2, 1, cream);
        rect(24, 15, 7, 2, pale_rose);
        rect(23, 13, 9, 2, muted);
        rect(25, 12, 7, 1, cream);
        rect(35, 14 - lift, 4, 3, {173, 115, 100});
        for (int y = 10; y < 14; ++y) {
            const int leaning = static_cast<int>(std::lround(bend * (14 - y) / 4.0));
            rect(36 + leaning, y - lift, 1, 1, sage);
        }
        rect(34 + bend, 11 - lift, 2, 2, {119, 159, 134});
        rect(37 + bend, (sway > 0.35 ? 10 : 11) - lift, 2, 2, sage);
    }
    rect(4, 21, 1, 2, wood);
    rect(37, 21, 1, 2, wood);

    // Each terminal cell holds two artwork pixels, one above the other.
    for (int y = 0; y < canvas.height() / 4; ++y) {
        for (int x = 0; x < canvas.width() / 2; ++x) {
            Cell cell;
            cell.foreground_color = pigment(pixels[y * 2][x]);
            cell.background_color = pigment(pixels[y * 2 + 1][x]);
            cell.character = cell.foreground_color == cell.background_color ? " " : "▀";
            canvas.DrawCell(x * 2, y * 4, cell);
        }
    }
}

}
