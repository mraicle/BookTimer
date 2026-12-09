#include "ui.hpp"

#include <ftxui/component/event.hpp>
#include <ftxui/dom/node.hpp>
#include <ftxui/screen/string.hpp>
#include <ftxui/screen/terminal.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace booktimer {
using namespace ftxui;
using namespace std::chrono;

namespace {

// Keep the footer and navigation fixed. The viewport translates only its content,
// and reflect() clips every mouse target to the same visible rectangle.
class Viewport : public Node {
public:
    Viewport(Element child, int& offset, int& maximum, Box& visible, bool reveal)
        : Node(Elements{std::move(child)}), offset_(offset), maximum_(maximum), visible_(visible), reveal_(reveal) {}

    void ComputeRequirement() override {
        Node::ComputeRequirement();
        requirement_ = children_[0]->requirement();
        requirement_.min_y = 1;
        requirement_.focused.enabled = false;
    }

    void SetBox(Box box) override {
        Node::SetBox(box);
        visible_ = box;
        const auto content = children_[0]->requirement();
        const int height = std::max(1, box.y_max - box.y_min + 1);
        maximum_ = std::max(0, content.min_y - height);
        if (reveal_ && content.focused.enabled) {
            const Box target = content.focused.box;
            if (target.y_min < offset_) offset_ = target.y_min;
            if (target.y_max >= offset_ + height) offset_ = target.y_max - height + 1;
        }
        offset_ = std::clamp(offset_, 0, maximum_);
        box.y_min -= offset_;
        box.y_max = box.y_min + std::max(content.min_y, height) - 1;
        children_[0]->SetBox(box);
    }

    void Render(Screen& screen) override {
        const Box previous = screen.stencil;
        screen.stencil = Box::Intersection(previous, box_);
        Node::Render(screen);
        screen.stencil = previous;
    }

private:
    int& offset_;
    int& maximum_;
    Box& visible_;
    bool reveal_;
};

class Curtain : public Node {
public:
    Curtain(Element view, double progress) : Node(Elements{std::move(view)}), progress_(progress) {}

    void ComputeRequirement() override {
        Node::ComputeRequirement();
        requirement_ = children_[0]->requirement();
    }

    void SetBox(Box box) override {
        Node::SetBox(box);
        children_[0]->SetBox(box);
    }

    void Render(Screen& screen) override {
        Node::Render(screen);
        const Box area = Box::Intersection(box_, screen.stencil);
        const int height = box_.y_max - box_.y_min + 1;
        const int edge = box_.y_min + static_cast<int>(std::ceil(height * progress_));
        for (int y = std::max(edge, area.y_min); y <= area.y_max; ++y) {
            for (int x = area.x_min; x <= area.x_max; ++x) {
                auto& cell = screen.CellAt(x, y);
                cell = Cell{};
                cell.background_color = pigment(y == edge ? border : midnight);
            }
        }
    }

private:
    double progress_;
};

class Backdrop : public Node {
public:
    explicit Backdrop(Element view) : Node(Elements{std::move(view)}) {}

    void ComputeRequirement() override {
        Node::ComputeRequirement();
        requirement_ = children_[0]->requirement();
    }

    void SetBox(Box box) override {
        Node::SetBox(box);
        children_[0]->SetBox(box);
    }

    void Render(Screen& screen) override {
        Node::Render(screen);
        const auto area = Box::Intersection(box_, screen.stencil);
        const auto shade = pigment(blend(midnight, muted, 0.42));
        for (int y = area.y_min; y <= area.y_max; ++y) {
            for (int x = area.x_min; x <= area.x_max; ++x) {
                auto& cell = screen.CellAt(x, y);
                cell.dim = true;
                cell.foreground_color = shade;
            }
        }
    }
};

}

std::string fit_text(std::string value, int columns) {
    if (string_width(value) <= columns) return value;
    if (columns < 4) return std::string(std::max(0, columns), '.');
    std::string result;
    int used = 0;
    for (const auto& glyph : Utf8ToGlyphs(value)) {
        const int length = string_width(glyph);
        if (used + length > columns - 3) break;
        result += glyph;
        used += length;
    }
    return result + "...";
}

namespace {

std::size_t next_glyph(const std::string& value, std::size_t position) {
    if (position == value.size()) return position;
    do { ++position; } while (position < value.size() && (value[position] & 0xC0) == 0x80);
    return position;
}

std::size_t previous_glyph(const std::string& value, std::size_t position) {
    if (position == 0) return position;
    do { --position; } while (position > 0 && (value[position] & 0xC0) == 0x80);
    return position;
}

std::string repeat(std::string_view glyph, int count) {
    std::string result;
    for (int i = 0; i < count; ++i) result += glyph;
    return result;
}

bool student_page(Page page) {
    return page >= Page::home && page <= Page::student_orders;
}

std::string nav_id(Page page) {
    return "nav-" + std::to_string(static_cast<int>(page));
}

}

Color pigment(Ink value) { return Color::RGB(value.r, value.g, value.b); }

Ink blend(Ink from, Ink to, double amount) {
    const auto mix = [amount](int a, int b) { return static_cast<int>(std::lround(a + (b - a) * amount)); };
    return {mix(from.r, to.r), mix(from.g, to.g), mix(from.b, to.b)};
}

Element label(std::string value, Ink ink) { return text(std::move(value)) | color(pigment(ink)); }

Element clipped(std::string value, int columns, Ink ink) { return label(fit_text(std::move(value), columns), ink); }

Element copy(std::string value, Ink ink) { return paragraph(std::move(value)) | color(pigment(ink)); }

Element point(std::string value, Ink ink) { return label(std::move(value), ink) | bold; }

Element space(int columns) { return filler() | size(WIDTH, EQUAL, columns); }

Element gap(int rows) { return filler() | size(HEIGHT, EQUAL, rows); }

Element slab(Element content, Ink edge) {
    return hbox({space(1) | bgcolor(pigment(edge)), space(2), std::move(content) | flex, space(2)}) |
           bgcolor(pigment(surface));
}

Element detail(std::string key, std::string value, Ink ink) {
    return hbox({label(std::move(key), muted) | size(WIDTH, EQUAL, 14), copy(std::move(value), ink) | xflex});
}

Ink status_ink(Status status) {
    if (status == Status::pending) return gold;
    if (status == Status::cancelled || status == Status::rejected) return pale_rose;
    return sage;
}

Element order_details(const Order& order) {
    Elements rows{
        point(order_ref(order.id) + "  /  " + status_name(order.status), status_ink(order.status)),
        gap(),
        copy(order.title, cream),
        detail("Copies", std::to_string(order.quantity)),
        detail("Order total", price_label(std::int64_t{order.quantity} * order.unit_price)),
        detail("Payment", order.status == Status::completed ? "Collected at pickup" :
            active(order.status) ? "Pay at pickup" : "Nothing due"),
        gap()
    };
    if (order.pickup) {
        rows.push_back(point(active(order.status) ? "PICKUP" : "PICKUP RECORD", muted));
        rows.push_back(label(iso_date(order.pickup->date) + "  " + order.pickup->time + " Manila"));
        rows.push_back(copy(order.pickup->location, cream));
    } else {
        rows.push_back(copy(active(order.status) ? "The provider has yet to assign a pickup." : "No pickup was recorded."));
    }
    if (!order.note.empty()) rows.push_back(copy(order.note));
    return vbox(std::move(rows));
}

Console::Console(App& terminal, bool reduced, bool ascii)
    : terminal_(terminal), ambient_([&terminal] { terminal.PostEvent(Event::Custom); }) {
    state.reduced_motion = reduced;
    state.ascii = ascii;
    if (reduced) go(Page::roles);
}

void Console::go(Page page, std::string requested_focus) {
    const Page before = state.page;
    const bool same_portal = (student_page(before) && student_page(page)) ||
                             (before >= Page::overview && page >= Page::overview);
    state.page = page;
    dialog_ = Dialog::none;
    commit_ = {};
    focused_ = std::move(requested_focus);
    if (focused_.empty()) {
        if (page == Page::roles) focused_ = "role-student";
        else if (page == Page::settings) focused_ = "setting-motion";
        else focused_ = nav_id(page);
    }
    hovered_.clear();
    notice_.clear();
    scroll_ = 0;
    reveal_focus_ = true;
    list_offsets_.clear();
    artwork_.reset(motion);
    motion.clear(same_portal);
    ambient_.enable(false);
}

void Console::focus(std::string id) {
    focused_ = std::move(id);
    reveal_focus_ = true;
}

void Console::notify(std::string message, bool error) {
    notice_ = std::move(message);
    notice_error_ = error;
    notice_started_ = Motion::Clock::now();
    motion.reset("notice");
}

void Console::result(std::string error, std::string success) {
    if (error.empty()) notify(std::move(success));
    else notify(std::move(error), true);
}

void Console::set_book_for_plan(int book_id) {
    state.planner = {};
    state.planner.book_id = book_id;
    const auto saved = std::ranges::find(state.plans, book_id, &Plan::book_id);
    if (saved != state.plans.end()) {
        state.planner.deadline = iso_date(saved->deadline);
        state.planner.study = std::to_string(saved->study_days);
        state.planner.extension = std::to_string(saved->extension_days);
    }
}

Element Console::take_control(Control control, Element view) {
    if (!registering_) return view;
    controls_.push_back(std::move(control));
    auto& item = controls_.back();
    if (item.id == focused_) view = view | ftxui::focus;
    return view | reflect(item.box);
}

Element Console::button(std::string id, std::string title, std::function<void()> action,
                        bool primary, bool selected, std::string group, int indent, std::string trailing) {
    const bool has_focus = registering_ && focused_ == id;
    const bool hover = registering_ && hovered_ == id;
    const double wash = motion.slide("hover/" + id, hover ? 1.0 : 0.0, 155, 0.0);
    const double slide = motion.slide("arrow/" + id, has_focus ? 2.0 : 0.0, 180, 0.0);
    const Ink base = has_focus ? Ink{75, 49, 68} : selected ? Ink{53, 41, 59} : surface;
    const Ink background = blend(base, {108, 55, 80}, wash * 0.7);
    const Ink foreground = blend(primary || has_focus ? gold : cream, pale_rose, wash * 0.55);
    const std::string mark = has_focus ? (state.ascii ? ">" : "›") : selected ? (state.ascii ? "*" : "◆") : " ";
    auto caption = label(std::move(title), foreground);
    if (primary || has_focus || selected) caption = caption | bold;
    const int offset = static_cast<int>(std::round(slide));
    Elements pieces{space(indent), space(offset), label(mark, has_focus ? gold : pale_rose),
                    space(2 - offset), std::move(caption)};
    if (!trailing.empty()) {
        pieces.push_back(filler());
        pieces.push_back(label(std::move(trailing), muted));
    }
    if (primary && trailing.empty()) pieces.push_back(space(1));
    pieces.push_back(space(1));
    return take_control({std::move(id), {}, std::move(action), std::move(group)},
                        hbox(std::move(pieces)) | bgcolor(pigment(background)));
}

Element Console::input(std::string id, std::string title, std::string& value,
                       std::string hint, int limit, bool compact, std::function<void()> on_change) {
    const bool has_focus = registering_ && focused_ == id;
    const int room = compact ? 5 : std::min(width_ < 102 ? 19 : 25, width_ - 22);
    auto& cursor = cursors_.try_emplace(id, value.size()).first->second;
    cursor = std::min(cursor, value.size());
    while (cursor > 0 && cursor < value.size() && (value[cursor] & 0xC0) == 0x80) --cursor;
    std::size_t first = 0;
    if (has_focus) {
        while (first < cursor && string_width(std::string_view(value).substr(first, cursor - first)) >= room - 1) {
            first = next_glyph(value, first);
        }
    }
    Element content;
    if (has_focus) {
        const auto right = next_glyph(value, cursor);
        const std::string before = value.substr(first, cursor - first);
        const std::string caret = cursor == right ? " " : value.substr(cursor, right - cursor);
        const int remaining = room - string_width(before) - string_width(caret);
        content = hbox({label(before), label(caret, midnight) | bgcolor(pigment(gold)),
                        clipped(value.substr(right), remaining)});
    } else {
        content = value.empty() ? clipped(hint, room, muted) : clipped(value, room);
    }
    auto field = hbox({space(1), std::move(content) | xflex, space(1)}) |
                 size(WIDTH, EQUAL, room + 2) |
                 bgcolor(pigment(has_focus ? Ink{75, 49, 68} : surface));
    field = take_control({std::move(id), {}, std::move(on_change), {}, &value, limit, 1, first}, std::move(field));
    if (title.empty()) return field;
    return hbox({label(std::move(title), muted) | size(WIDTH, EQUAL, 13), std::move(field)});
}

Element Console::stepper(std::string id, std::string title, std::string& value, int min, int max) {
    auto step = [&value, min, max](int delta) {
        value = std::to_string(std::clamp(whole_number(value, max).value_or(min) + delta, min, max));
    };
    auto less = button(id + "-less", "-", [step] { step(-1); });
    auto field = input(id, {}, value, "0", 3, true);
    auto more = button(id + "-more", "+", [step] { step(1); });
    return hbox({label(std::move(title), muted) | size(WIDTH, EQUAL, 16),
                 std::move(less), space(1), std::move(field), space(1), std::move(more)});
}

void Console::reset_list(const std::string& id) {
    list_offsets_.erase(id);
}

Element Console::list(std::string id, const std::vector<int>& entries, int selected,
                      const std::function<Element(int)>& row, std::string empty, int limit) {
    if (entries.empty()) return slab(vbox({gap(), copy(std::move(empty)), gap()}));
    const int count = static_cast<int>(entries.size());
    const auto current = std::ranges::find(entries, selected);
    const int maximum = std::max(0, count - limit);
    auto& offset = list_offsets_.try_emplace(id, current == entries.end() ? 0 :
        std::clamp(static_cast<int>(current - entries.begin()) - limit + 1, 0, maximum)).first->second;
    offset = std::clamp(offset, 0, maximum);
    const int end = std::min(count, offset + limit);
    Elements contents;
    for (int i = offset; i < end; ++i) contents.push_back(row(entries[i]));
    auto view = vbox(std::move(contents));
    if (registering_) {
        lists_.push_back({id, {}, count, limit, id + "-" + std::to_string(entries[offset]),
                          id + "-" + std::to_string(entries[end - 1]),
                          offset > 0 ? id + "-" + std::to_string(entries[offset - 1]) : "",
                          end < count ? id + "-" + std::to_string(entries[end]) : ""});
        view = view | reflect(lists_.back().box);
    }
    if (count <= limit) return view;
    auto previous = button(id + "-previous", state.ascii ? "^" : "↑",
                           [this, id] { scroll_list(id, -1); });
    auto next = button(id + "-next", state.ascii ? "v" : "↓",
                       [this, id] { scroll_list(id, 1); });
    auto range = label(std::to_string(offset + 1) + "-" + std::to_string(end) + " / " + std::to_string(count), muted);
    return vbox({std::move(view), gap(), hbox({std::move(range), filler(), std::move(previous), space(1), std::move(next)})});
}

Element Console::columns(Element left, Element right, int share) const {
    if (!wide()) return vbox({std::move(left), gap(2), std::move(right)});
    return hbox({std::move(left) | size(WIDTH, EQUAL, (width_ - 4) * share / 100),
                 space(4), std::move(right) | xflex});
}

Element Console::counter(std::string key, std::string title, int target) {
    const auto current = std::lround(motion.slide("count/" + key, target, 620, 0.0, 110));
    return vbox({point(std::to_string(current), gold), label(std::move(title), muted)});
}

Element Console::artwork(bool open_book) {
    const bool ascii = state.ascii || Terminal::ColorSupport() == Terminal::Color::Palette1;
    const bool animated = !state.reduced_motion && dialog_ == Dialog::none;
    return artwork_.view(motion, ambient_, started_, open_book ? Artwork::Scene::book : Artwork::Scene::shelf,
                         width_, ascii, animated, animated && artwork_uncovered_);
}

Element Console::startup() {
    const double reveal = motion.slide("opening", 1.0, 1450, 0.0);
    const int sweep = static_cast<int>(24 * reveal);
    auto content = vbox({
        artwork(true), gap(), point("B O O K T I M E R", blend(border, gold, reveal)) | hcenter,
        label("Every page counts.", blend(border, cream, reveal)) | hcenter, gap(),
        hbox({label(repeat(state.ascii ? "=" : "━", sweep), rose),
              label(repeat(state.ascii ? "-" : "─", 24 - sweep), border)}) | hcenter,
        gap(), button("startup-skip", "Skip intro", [this] { go(Page::roles); }) | hcenter
    });
    return std::move(content) | center;
}

Element Console::roles() {
    const double wash = motion.slide("role-title", 1.0, 320, 0.0);
    auto menu = [this](int index, std::string id, std::string title, std::string summary, auto action) {
        const double entered = motion.slide("entry/" + id, 1.0, 320, 0.0, index * 65);
        auto row = button(std::move(id), std::move(title), action, index == 0, {}, "role",
                          static_cast<int>((1 - entered) * 8), width_ > 51 ? std::move(summary) : "");
        return std::move(row) | size(WIDTH, EQUAL, wide() ? 48 : std::min(width_, 48));
    };
    Elements menu_rows{point("A F T E R   H O U R S", blend(border, pale_rose, wash)),
                       gap(), point("BookTimer", gold), label("Every page counts."), gap(),
                       menu(0, "role-student", "Student", "Study & order", [this] { go(Page::home); }),
                       menu(1, "role-provider", "Provider", "Manage the shelves", [this] { go(Page::overview); }),
                       menu(2, "role-settings", "Settings", "Motion & display", [this] { go(Page::settings); }),
                       menu(3, "role-exit", "Exit", "Close BookTimer", [this] { exit_prompt(); })};
    auto room = vbox({artwork(true), label("THE LATE-NIGHT READING ROOM", muted) | hcenter});
    if (!wide()) return vbox({gap(), vbox(std::move(menu_rows)), gap(2), std::move(room)});
    return vbox({gap(short_window() ? 1 : 3), columns(vbox(std::move(menu_rows)), std::move(room), 46)});
}

Element Console::settings() {
    auto reduced = button("setting-motion", state.reduced_motion ? "Motion: Reduced" : "Motion: Full", [this] {
        state.reduced_motion = !state.reduced_motion;
        motion.clear();
        notify(state.reduced_motion ? "Reduced motion enabled." : "Full motion enabled.");
    }, true);
    auto symbols = button("setting-ascii", state.ascii ? "Symbols: ASCII" : "Symbols: Unicode",
                          [this] { state.ascii = !state.ascii; });
    auto back = button("setting-back", "Return to roles", [this] { go(Page::roles, "role-settings"); });
    return vbox({
        gap(), point("Settings", gold), gap(),
        label("APPEARANCE", pale_rose), std::move(reduced),
        copy("Reduced motion turns off transitions, animated meters, and ambient artwork."), gap(),
        std::move(symbols), copy("Use ASCII if terminal symbols appear misaligned."), gap(),
        std::move(back), gap(), copy("Settings apply for this session.")
    });
}

Element Console::navigation() {
    const bool student = student_page(state.page);
    const auto tabs = student ? std::array{
        std::pair{Page::home, "Home"}, std::pair{Page::planner, "Study Planner"},
        std::pair{Page::books, "Books"}, std::pair{Page::student_orders, "Orders"}
    } : std::array{
        std::pair{Page::overview, "Overview"}, std::pair{Page::inventory, "Inventory"},
        std::pair{Page::provider_orders, "Orders"}, std::pair{Page::pickups, "Pickups"}
    };
    Elements items;
    for (const auto& [page, title] : tabs) {
        auto item = button(nav_id(page), title, [this, page] { if (state.page != page) go(page); },
                           false, state.page == page, "nav");
        items.push_back(std::move(item));
        items.push_back(space(1));
    }
    auto roles_button = button("nav-roles", width_ >= 60 ? "Return to roles" : "Roles",
                               [this, student] { go(Page::roles, student ? "role-student" : "role-provider"); },
                               false, false, "nav");
    const int rule_width = width_;
    const auto marker = [this, rule_width](int target) {
        const int x = std::clamp(static_cast<int>(std::round(motion.slide("nav-position", target, 200, 0))),
                                 0, rule_width - 5);
        return hbox({label(repeat(state.ascii ? "-" : "─", x), border),
                     label(repeat(state.ascii ? "=" : "━", 5), gold),
                     label(repeat(state.ascii ? "-" : "─", rule_width - x - 5), border)});
    };
    const int index = static_cast<int>(state.page) - static_cast<int>(tabs.front().first);
    if (width_ >= 66) {
        items.push_back(filler());
        items.push_back(std::move(roles_button));
        constexpr std::array student_x{0, 9, 27, 37};
        constexpr std::array provider_x{0, 13, 27, 38};
        return vbox({hbox(std::move(items)), marker(student ? student_x[index] : provider_x[index])});
    }
    return vbox({hbox({items[0], items[1], items[2], filler(), std::move(roles_button)}),
                 hbox({items[4], items[5], items[6]}),
                 label(repeat(state.ascii ? "-" : "─", rule_width), border)});
}

Element Console::footer() {
    Element hint;
    if (!notice_.empty()) {
        const auto age = motion.elapsed(notice_started_);
        const bool bloom = !state.reduced_motion && age < 520;
        if (bloom) motion.slide("notice", 1, 520, 0);
        const Ink ink = notice_error_ ? pale_rose : sage;
        const std::string mark = notice_error_ ? "!" : state.ascii ? "+" : bloom && age < 220 ? "✦" : "✓";
        const int drift = bloom ? static_cast<int>((520 - age) / 180) : 0;
        hint = hbox({space(drift), point(mark + "  ", ink), clipped(notice_, width_ - drift - 4, ink)});
    } else if (dialog_ != Dialog::none) {
        hint = label(width_ < 60 ? "Tab move  Enter select  Esc close" : "TAB  Move focus    ENTER  Select    ESC  Close dialog", muted);
    } else {
        hint = label(width_ < 66 ? "Tab move  Enter select  Esc back" :
                     "TAB / SHIFT+TAB  Move focus     ENTER  Select     ESC  Back", muted);
    }
    return vbox({label(repeat(state.ascii ? "-" : "─", width_), border),
                 hbox({std::move(hint), filler(),
                       label(maximum_scroll_ > 0 ? (scroll_ >= maximum_scroll_ ? "PgUp" : "PgDn") : "", pale_rose)})});
}

Element Console::OnRender() {
    const auto dimensions = Terminal::Size();
    rows_ = dimensions.dimy;
    width_ = std::min(dimensions.dimx - 4, 112);
    controls_.clear();
    lists_.clear();
    registering_ = true;
    artwork_.begin_frame();
    artwork_uncovered_ = false;
    motion.begin_frame(state.reduced_motion);
    if (started_ == Motion::Clock::time_point{}) started_ = Motion::Clock::now();
    if (state.page == Page::startup && motion.elapsed(started_) >= 1400) go(Page::roles);
    const bool enough_room = width_ >= 39 && rows_ >= 16;
    if (!enough_room || state.reduced_motion || dialog_ != Dialog::none ||
        (state.page != Page::roles && state.page != Page::home)) {
        ambient_.enable(false);
    }
    Element view;
    if (!enough_room) {
        artwork_.reset(motion);
        if (state.page == Page::startup) go(Page::roles);
        view = vbox({point("BookTimer", gold), copy("Resize to at least 43 columns by 16 rows."),
                     copy("Esc returns to the role menu.")}) | center;
    } else if (state.page == Page::startup) {
        view = startup();
    } else {
        registering_ = dialog_ == Dialog::none;
        const bool portal = state.page >= Page::home;
        const std::string edition = student_page(state.page) ? "STUDENT" : "PROVIDER";
        auto header = hbox({point("BOOKTIMER", cream), label(" / AFTER HOURS", pale_rose), filler(),
                            label(width_ < 58 ? "DEMO DATA" : "FICTIONAL DEMO", gold)});
        auto nav = portal ? navigation() : label(repeat(state.ascii ? "-" : "─", width_), border);
        const double entrance = motion.slide("page-entrance", 1, 245, 0);
        artwork_uncovered_ = entrance >= 1;
        auto body = state.page == Page::roles ? roles() : state.page == Page::settings ? settings() :
                    student_page(state.page) ? student_screen(*this) : provider_screen(*this);
        auto pane = std::make_shared<Viewport>(std::move(body), scroll_, maximum_scroll_, viewport_, reveal_focus_);
        reveal_focus_ = false;
        Element painted = pane;
        if (entrance < 1 && dialog_ == Dialog::none) painted = std::make_shared<Curtain>(std::move(painted), entrance);
        auto mast = portal ? hbox({label(edition + " PORTAL", muted), filler(),
                                  label("DEMO DATE  " + iso_date(demo_today), muted)}) : gap(0);
        view = vbox({gap(rows_ >= 26 ? 1 : 0), std::move(header), std::move(mast), gap(),
                     std::move(nav), std::move(painted) | flex, footer()}) |
               size(WIDTH, EQUAL, width_) | hcenter;
        if (dialog_ != Dialog::none) {
            registering_ = true;
            view = dbox({std::make_shared<Backdrop>(std::move(view)), modal()});
        }
    }
    if (find_if(controls_.begin(), controls_.end(), [this](const Control& item) { return item.id == focused_; }) ==
        controls_.end() && !controls_.empty()) focused_ = controls_.front().id;
    if (motion.running()) terminal_.RequestAnimationFrame();
    return std::move(view) | bgcolor(pigment(midnight));
}

void Console::open_dialog(Dialog dialog, std::string first_focus) {
    return_focus_ = focused_;
    dialog_ = dialog;
    artwork_.reset(motion);
    ambient_.enable(false);
    motion.reset("dialog");
    hovered_.clear();
    notice_.clear();
    focus(std::move(first_focus));
}

void Console::close_dialog() {
    dialog_ = Dialog::none;
    commit_ = {};
    hovered_.clear();
    focus(std::exchange(return_focus_, {}));
}

void Console::confirm(std::string title, std::string body, std::string action, std::function<void()> commit) {
    dialog_title_ = std::move(title);
    dialog_body_ = std::move(body);
    dialog_action_ = std::move(action);
    commit_ = std::move(commit);
    open_dialog(Dialog::confirmation, "dialog-back");
}

void Console::exit_prompt() {
    confirm("Close BookTimer?", "Books, orders, and study plans reset when you exit this demo.", "Exit BookTimer",
            [this] { ambient_.enable(false); terminal_.Exit(); });
}

void Console::show_calendar() {
    month_ = parse_date(state.planner.deadline).value_or(demo_today);
    open_dialog(Dialog::calendar, "cal-" + iso_date(month_));
}

void Console::show_book_picker() {
    picker_search_.clear();
    list_offsets_.erase("picker");
    open_dialog(Dialog::book_picker, "picker-search");
}

Element Console::calendar() {
    const auto original = parse_date(state.planner.deadline);
    const year_month_day current{month_};
    const year_month period = current.year()/current.month();
    auto shift_month = [this, period](int delta) {
        const auto shifted = period + months{delta};
        if (int(shifted.year()) < 1900 || int(shifted.year()) > 2099) return;
        month_ = Date{shifted/1};
    };
    auto previous = button("cal-prev", "<", [shift_month] { shift_month(-1); });
    auto next = button("cal-next", ">", [shift_month] { shift_month(1); });
    Elements rows{hbox({std::move(previous), filler(), point(month_name(month_) + " " + std::to_string(int(current.year()))),
                        filler(), std::move(next)}), gap(), label("   Mo  Tu  We  Th  Fr  Sa  Su", muted)};
    const Date first = period/1;
    const int start = static_cast<int>(weekday(first).iso_encoding()) - 1;
    const int count = static_cast<int>(unsigned(year_month_day_last{period/last}.day()));
    for (int week = 0; week * 7 < start + count; ++week) {
        Elements days_row{space(1)};
        for (int weekday_index = 0; weekday_index < 7; ++weekday_index) {
            const int day = week * 7 + weekday_index - start + 1;
            if (day < 1 || day > count) {
                days_row.push_back(space(4));
                continue;
            }
            const Date date = period/unsigned(day);
            const std::string date_text = iso_date(date);
            const std::string number = day < 10 ? " " + std::to_string(day) : std::to_string(day);
            const std::string id = "cal-" + date_text;
            const bool selected = original && date == *original;
            const bool focused = focused_ == id;
            const double hover = motion.slide("hover/" + id, hovered_ == id ? 1 : 0, 155, 0);
            auto cell = label((focused ? ">" : selected ? "*" : " ") + number + " ", focused ? gold : cream) |
                        bgcolor(pigment(blend(focused || selected ? border : surface, rose, hover * 0.8)));
            days_row.push_back(take_control({id, {}, [this, date_text] {
                state.planner.deadline = date_text;
                close_dialog();
            }, "calendar"}, std::move(cell)));
        }
        rows.push_back(hbox(std::move(days_row)));
    }
    rows.push_back(button("cal-close", "Close", [this] { close_dialog(); }));
    return vbox(std::move(rows));
}

Element Console::book_picker() {
    std::vector<int> results;
    for (const auto& book : state.books) if (matches(book, picker_search_)) results.push_back(book.id);
    auto search = input("picker-search", "Find a book", picker_search_, "Title or author", 60, false,
                        [this] { reset_list("picker"); });
    auto shelf = list("picker", results, state.planner.book_id, [this](int id) {
        const auto& book = *state.book(id);
        const int stock = state.available(book);
        return button("picker-" + std::to_string(id), fit_text(book.title, width_ < 55 ? 22 : 33), [this, id] {
            state.planner.book_id = id;
            close_dialog();
        }, false, id == state.planner.book_id, "picker",
        0, width_ >= 50 ? (stock > 0 ? "In stock" : book.restock ? "Restock due" : "Unavailable") : "");
    }, "No books match.", rows_ < 23 ? 3 : 6);
    return vbox({std::move(search), gap(), std::move(shelf), gap(),
                 button("picker-close", "Close", [this] { close_dialog(); })});
}

Element Console::modal() {
    const double opening = motion.slide("dialog", 1, 185, 0);
    Element content;
    std::string heading;
    if (dialog_ == Dialog::calendar) {
        heading = "Choose a deadline";
        content = calendar();
    } else if (dialog_ == Dialog::book_picker) {
        heading = "Choose a fictional title";
        content = book_picker();
    } else {
        heading = dialog_title_;
        auto back = button("dialog-back", "Go back", [this] { close_dialog(); });
        auto apply = button("dialog-commit", dialog_action_, [this] {
            const auto commit = commit_;
            close_dialog();
            if (commit) commit();
        }, true);
        content = vbox({copy(dialog_body_, cream), gap(), hbox({std::move(back), filler(), std::move(apply)})});
    }
    const int box_width = dialog_ == Dialog::calendar ? 37 : std::min(60, width_);
    auto panel = slab(vbox({gap(), point(std::move(heading), blend(pale_rose, gold, opening)), gap(),
                            std::move(content), gap()}), blend(border, rose, opening));
    return vbox({gap(static_cast<int>((1 - opening) * 4)),
                 std::move(panel) | size(WIDTH, EQUAL, box_width) | clear_under}) | center;
}

bool Console::scroll_list(const std::string& id, int delta) {
    const auto list = std::ranges::find(lists_, id, &ListArea::id);
    if (list == lists_.end()) return false;
    auto& offset = list_offsets_[id];
    const int next = std::clamp(offset + delta, 0, std::max(0, list->count - list->limit));
    if (next == offset) return false;
    const auto item = std::ranges::find(controls_, focused_, &Control::id);
    if (item != controls_.end() && item->group == id) {
        const auto first = std::ranges::find(controls_, list->first_id, &Control::id);
        const auto last = std::ranges::find(controls_, list->last_id, &Control::id);
        if (first != controls_.end() && last != controls_.end()) {
            if (item - first < next - offset) focus((first + std::min(next - offset, static_cast<int>(last - first)))->id);
            if (last - item < offset - next) focus((last - std::min(offset - next, static_cast<int>(last - first)))->id);
        }
    }
    offset = next;
    return true;
}

bool Console::mouse_event(Event event) {
    const auto mouse = event.mouse();
    if (dialog_ == Dialog::none && !state.reduced_motion) artwork_.point_at(mouse.x, mouse.y);
    if (mouse.button == Mouse::WheelUp || mouse.button == Mouse::WheelDown) {
        const int delta = mouse.button == Mouse::WheelUp ? -1 : 1;
        for (const auto& area : lists_) {
            if (area.box.Contain(mouse.x, mouse.y) && scroll_list(area.id, delta)) {
                hovered_.clear();
                return true;
            }
        }
        if (dialog_ == Dialog::none && viewport_.Contain(mouse.x, mouse.y)) {
            scroll_ = std::clamp(scroll_ + 3 * delta, 0, maximum_scroll_);
        }
        hovered_.clear();
        return true;
    }
    const auto hit = std::ranges::find_if(controls_, [&](const Control& target) {
        return target.box.Contain(mouse.x, mouse.y);
    });
    hovered_ = hit == controls_.end() ? "" : hit->id;
    if (mouse.button != Mouse::Left || mouse.motion != Mouse::Pressed) return true;
    if (hit == controls_.end()) {
        if (dialog_ == Dialog::none && !state.reduced_motion) artwork_.click();
        return true;
    }
    focus(hit->id);
    if (hit->field) {
        const auto& value = *hit->field;
        int distance = std::max(0, mouse.x - hit->box.x_min - hit->field_x);
        std::size_t cursor = hit->shown_from;
        while (cursor < value.size() && distance > 0) {
            const auto next = next_glyph(value, cursor);
            distance -= string_width(std::string_view(value).substr(cursor, next - cursor));
            cursor = next;
        }
        cursors_[hit->id] = cursor;
    } else if (hit->action) {
        hit->action();
    }
    return true;
}

bool Console::edit(Control& control, const Event& event) {
    auto& value = *control.field;
    auto& cursor = cursors_[control.id];
    const auto previous = previous_glyph(value, cursor);
    const auto next = next_glyph(value, cursor);
    bool changed = true;
    if (event == Event::ArrowLeft) { cursor = previous; changed = false; }
    else if (event == Event::ArrowRight) { cursor = next; changed = false; }
    else if (event == Event::Home) { cursor = 0; changed = false; }
    else if (event == Event::End) { cursor = value.size(); changed = false; }
    else if (event == Event::CtrlU) { value.clear(); cursor = 0; }
    else if (event == Event::Backspace) { value.erase(previous, cursor - previous); cursor = previous; }
    else if (event == Event::Delete) value.erase(cursor, next - cursor);
    else if (event.is_character()) {
        const auto key = event.character();
        const bool printable = string_width(key) > 0 && std::ranges::none_of(key, [](unsigned char c) {
            return c < 32 || c == 127;
        });
        if (printable && value.size() + key.size() <= static_cast<std::size_t>(control.limit)) {
            value.insert(cursor, key);
            cursor += key.size();
        }
    } else return false;
    if (changed && control.action) control.action();
    return true;
}

void Console::move_focus(int direction) {
    if (controls_.empty()) return;
    const auto current = std::ranges::find(controls_, focused_, &Control::id);
    const int count = static_cast<int>(controls_.size());
    const int index = current == controls_.end() ? 0 :
                      (static_cast<int>(current - controls_.begin()) + direction + count) % count;
    focus(controls_[index].id);
}

bool Console::OnEvent(Event event) {
    if (event == Event::Custom) return true;
    if (state.page == Page::startup) {
        if (event == Event::Escape || event == Event::Return || event == Event::Character(' ')) go(Page::roles);
        else if (event.is_mouse()) mouse_event(event);
        return true;
    }
    if (event.is_mouse()) return mouse_event(event);
    if (event == Event::Escape) {
        if (dialog_ != Dialog::none) close_dialog();
        else if (state.page == Page::roles) {
            if (width_ < 39 || rows_ < 16) terminal_.Exit();
            else exit_prompt();
        } else go(Page::roles, state.page == Page::settings ? "role-settings" :
                  student_page(state.page) ? "role-student" : "role-provider");
        return true;
    }
    if (event == Event::Tab || event == Event::TabReverse) {
        move_focus(event == Event::Tab ? 1 : -1);
        return true;
    }
    auto current = std::ranges::find(controls_, focused_, &Control::id);
    if (current != controls_.end() && current->field && edit(*current, event)) return true;
    if (event == Event::Return || event == Event::Character(' ')) {
        if (current != controls_.end() && !current->field && current->action) current->action();
        else if (event == Event::Return) move_focus(1);
        return true;
    }
    if (event == Event::PageUp || event == Event::PageDown) {
        if (dialog_ == Dialog::none) {
            const int step = std::max(2, viewport_.y_max - viewport_.y_min - 1);
            scroll_ = std::clamp(scroll_ + (event == Event::PageUp ? -step : step), 0, maximum_scroll_);
        }
        return true;
    }
    const bool up = event == Event::ArrowUp;
    const bool down = event == Event::ArrowDown;
    const bool left = event == Event::ArrowLeft;
    const bool right = event == Event::ArrowRight;
    if (!up && !down && !left && !right) return false;
    const int direction = up || left ? -1 : 1;
    if (current != controls_.end() && current->group == "calendar") {
        const Date current_date = *parse_date(current->id.substr(4));
        const Date next_date = current_date + days{(up || down ? 7 : 1) * direction};
        const std::string next = iso_date(next_date);
        if (parse_date(next)) {
            month_ = next_date;
            focus("cal-" + next);
        }
    } else if (current != controls_.end() && !current->group.empty() && (up || down)) {
        const auto area = std::ranges::find(lists_, current->group, &ListArea::id);
        const bool at_edge = area != lists_.end() && current->id == (up ? area->first_id : area->last_id);
        if (at_edge && scroll_list(current->group, direction)) focus(up ? area->before_id : area->after_id);
        else move_focus(direction);
    } else {
        move_focus(direction);
    }
    return true;
}

}
