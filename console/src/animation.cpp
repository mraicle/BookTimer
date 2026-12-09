#include "animation.hpp"

#include <algorithm>

namespace booktimer {
using namespace std::chrono;

void Motion::begin_frame(bool reduced) {
    now_ = Clock::now();
    running_ = false;
    reduced_ = reduced;
}

void Motion::clear(bool preserve_navigation) {
    std::erase_if(tracks_, [preserve_navigation](const auto& track) {
        return !preserve_navigation || track.first != "nav-position";
    });
}

void Motion::reset(const std::string& key) {
    tracks_.erase(key);
}

double Motion::slide(const std::string& key, double target, int milliseconds,
                     double initial, int delay) {
    if (reduced_) return target;
    auto& track = tracks_.try_emplace(key, Track{initial, target, now_ + std::chrono::milliseconds{delay}}).first->second;
    const double progress = std::clamp(elapsed(track.start) / milliseconds, 0.0, 1.0);
    const double eased = 1.0 - (1.0 - progress) * (1.0 - progress) * (1.0 - progress);
    const double current = track.from + (track.to - track.from) * eased;
    if (track.to != target) track = {current, target, now_};
    running_ |= track.from != track.to && (progress < 1.0 || current != target);
    return current;
}

double Motion::elapsed(Clock::time_point since) const {
    return duration<double, std::milli>(now_ - since).count();
}

double Motion::progress(std::optional<Clock::time_point>& start, milliseconds duration) {
    if (reduced_ || !start) return 1.0;
    const double fraction = std::clamp(elapsed(*start) / duration.count(), 0.0, 1.0);
    if (fraction < 1.0) running_ = true;
    else start.reset();
    return fraction;
}

AmbientClock::AmbientClock(std::function<void()> redraw)
    : worker_([this, redraw = std::move(redraw)](std::stop_token stop) {
          std::unique_lock lock(mutex_);
          while (!stop.stop_requested()) {
              if (!changed_.wait(lock, stop, [this] { return enabled_; })) break;
              const bool paused = changed_.wait_for(lock, stop, milliseconds{120}, [this] { return !enabled_; });
              if (!paused && !stop.stop_requested()) redraw();
          }
      }) {}

void AmbientClock::enable(bool enabled) {
    {
        std::lock_guard lock(mutex_);
        if (enabled_ == enabled) return;
        enabled_ = enabled;
    }
    changed_.notify_all();
}

}
