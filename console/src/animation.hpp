#pragma once

#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>

namespace booktimer {

class Motion {
public:
    using Clock = std::chrono::steady_clock;

    void begin_frame(bool reduced);
    void clear(bool preserve_navigation = false);
    void reset(const std::string& key);
    double slide(const std::string& key, double target, int milliseconds,
                 double initial, int delay = 0);
    double progress(std::optional<Clock::time_point>& start, std::chrono::milliseconds duration);
    double elapsed(Clock::time_point since) const;
    bool running() const { return running_; }

private:
    struct Track {
        double from;
        double to;
        Clock::time_point start;
    };

    std::unordered_map<std::string, Track> tracks_;
    Clock::time_point now_{};
    bool reduced_ = false;
    bool running_ = false;
};

// The worker only posts a redraw event. All application state stays on the UI thread.
class AmbientClock {
public:
    explicit AmbientClock(std::function<void()> redraw);
    void enable(bool enabled);

private:
    std::mutex mutex_;
    std::condition_variable_any changed_;
    bool enabled_ = false;
    std::jthread worker_;
};

}
