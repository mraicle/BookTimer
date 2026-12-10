#pragma once

#include "animation.hpp"
#include "artwork.hpp"
#include "async_store.hpp"
#include "state.hpp"

#include <ftxui/component/app.hpp>
#include <ftxui/component/component_base.hpp>
#include <ftxui/dom/elements.hpp>
#include <ftxui/screen/box.hpp>

#include <deque>
#include <functional>
#include <string_view>
#include <unordered_map>

namespace booktimer {

using ftxui::Element;

struct Ink {
    int r, g, b;
};

inline constexpr Ink midnight{24, 21, 30};
inline constexpr Ink surface{39, 33, 46};
inline constexpr Ink rose{185, 94, 118};
inline constexpr Ink gold{235, 200, 145};
inline constexpr Ink cream{241, 230, 213};
inline constexpr Ink sage{173, 205, 165};
inline constexpr Ink muted{184, 166, 183};
inline constexpr Ink border{105, 80, 99};
inline constexpr Ink pale_rose{231, 156, 174};

ftxui::Color pigment(Ink ink);
Ink blend(Ink from, Ink to, double amount);
std::string fit_text(std::string value, int columns);
Element label(std::string value, Ink ink = cream);
Element clipped(std::string value, int columns, Ink ink = cream);
Element copy(std::string value, Ink ink = muted);
Element point(std::string value, Ink ink = gold);
Element space(int columns);
Element gap(int rows = 1);
Element slab(Element content, Ink edge = border);
Element detail(std::string key, std::string value, Ink ink = cream);
Ink status_ink(Status status);
Element order_details(const Order& order);

class Console : public ftxui::ComponentBase {
public:
    Console(ftxui::App& terminal, StoreOptions options, bool reduced, bool ascii);
    ~Console() override;
    Element OnRender() override;
    bool OnEvent(ftxui::Event event) override;
    bool Focusable() const override { return true; }

    State state;
    Motion motion;

    int width() const { return width_; }
    bool wide() const { return width_ >= 82; }
    bool short_window() const { return rows_ < 28; }
    void go(Page page, std::string focus = {});
    void focus(std::string id);
    void notify(std::string message, bool error = false);
    void perform(AsyncStore::Action action, std::string success, std::function<void(int)> completed = {});
    void mutate(std::function<void(Store&)> action, std::string success, std::function<void()> completed = {});
    Ink book_activity(int id);
    Ink order_activity(const Order& order);
    void set_book_for_plan(int book_id);
    void confirm(std::string title, std::string body, std::string action, std::function<void()> commit);
    void show_calendar();
    void show_book_picker(bool saved_only = false);
    void close_dialog();
    void reset_list(const std::string& id);

    Element button(std::string id, std::string title, std::function<void()> action,
                   bool primary = false, bool selected = false, std::string group = {},
                   int indent = 0, std::string trailing = {}, Ink trailing_ink = muted);
    Element input(std::string id, std::string title, std::string& value,
                  std::string hint, int limit, bool compact = false,
                  std::function<void()> on_change = {}, bool secret = false);
    Element stepper(std::string id, std::string title, std::string& value, int min, int max);
    Element list(std::string id, const std::vector<int>& entries, int selected,
                 const std::function<Element(int)>& row, std::string empty, int limit = 6);
    Element columns(Element left, Element right, int share = 54) const;
    Element counter(std::string key, std::string title, int target);
    Element artwork(bool open_book);

private:
    struct Control {
        std::string id;
        ftxui::Box box{};
        std::function<void()> action{};
        std::string group{};
        std::string* field = nullptr;
        int limit = 0;
        int field_x = 0;
        std::size_t shown_from = 0;
        bool secret = false;
    };

    struct ListArea {
        std::string id;
        ftxui::Box box{};
        int count;
        int limit;
        std::string first_id;
        std::string last_id;
        std::string before_id;
        std::string after_id;
    };

    enum class Dialog { none, confirmation, calendar, book_picker };

    ftxui::App& terminal_;
    AmbientClock ambient_;
    Artwork artwork_;
    std::deque<Control> controls_;
    std::deque<ListArea> lists_;
    std::unordered_map<std::string, int> list_offsets_;
    std::unordered_map<std::string, int> list_anchors_;
    bool preserve_list_positions_ = false;
    std::unordered_map<std::string, std::size_t> cursors_;
    std::string focused_;
    std::string hovered_;
    std::string return_focus_;
    bool reveal_focus_ = false;
    bool registering_ = true;
    bool artwork_uncovered_ = false;
    int width_ = 0;
    int rows_ = 0;
    int scroll_ = 0;
    int maximum_scroll_ = 0;
    ftxui::Box viewport_{};
    Motion::Clock::time_point started_{};
    Motion::Clock::time_point notice_started_{};
    std::string notice_;
    bool notice_error_ = false;
    Dialog dialog_ = Dialog::none;
    std::string dialog_title_, dialog_body_, dialog_action_;
    std::function<void()> commit_;
    Date month_{};
    std::string picker_search_;
    bool picker_saved_ = false;
    std::string username_, name_, password_;
    bool database_ready_ = false;
    bool working_ = false;
    bool demo_data_;
    bool demo_date_;
    bool setup_provider_;
    using Activity = std::unordered_map<int, std::optional<Motion::Clock::time_point>>;
    Activity new_books_, changed_orders_;
    AsyncStore store_;

    Element startup();
    Element roles();
    void authenticate();
    void sign_out();
    void receive_updates();
    Ink live_ink(Activity& activity, int id, Ink base);
    Element settings();
    Element navigation();
    Element modal();
    Element calendar();
    Element book_picker();
    Element take_control(Control control, Element view);
    Element footer();
    bool mouse_event(ftxui::Event event);
    bool edit(Control& control, const ftxui::Event& event);
    void move_focus(int direction);
    bool scroll_list(const std::string& id, int delta);
    void open_dialog(Dialog dialog, std::string first_focus);
    void exit_prompt();
};

Element student_screen(Console& ui);
Element provider_screen(Console& ui);

}
