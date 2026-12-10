#include "async_store.hpp"

#include <utility>

namespace booktimer {
using namespace std::chrono_literals;

AsyncStore::AsyncStore(StoreOptions options, std::function<void()> wake)
    : options_(std::move(options)), wake_(std::move(wake)),
      worker_([this](std::stop_token stop) { run(stop); }) {}

void AsyncStore::submit(Action action, Completion complete) {
    {
        std::lock_guard lock(mutex_);
        jobs_.push_back({std::move(action), std::move(complete)});
    }
    ready_.notify_all();
}

std::deque<AsyncStore::Update> AsyncStore::take_updates() {
    std::lock_guard lock(mutex_);
    return std::exchange(updates_, {});
}

void AsyncStore::publish(Update update) {
    {
        std::lock_guard lock(mutex_);
        updates_.push_back(std::move(update));
    }
    wake_();
}

void AsyncStore::run(std::stop_token stop) {
    using Clock = std::chrono::steady_clock;
    std::optional<Store> store;
    std::string last_warning;
    int known_version = -1;
    Date known_date{};
    auto next_check = Clock::now();
    while (!stop.stop_requested()) {
        Job job;
        {
            std::unique_lock lock(mutex_);
            ready_.wait_until(lock, stop, next_check, [this] { return !jobs_.empty(); });
            if (stop.stop_requested()) break;
            if (!jobs_.empty()) {
                job = std::move(jobs_.front());
                jobs_.pop_front();
            }
        }

        Update update;
        try {
            if (!store) store.emplace(options_);
            if (job.action) {
                update.complete = std::move(job.complete);
                try {
                    update.value = job.action(*store);
                } catch (const StoreError& error) {
                    update.error = error.what();
                } catch (const std::exception&) {
                    update.error = "Could not finish the requested operation.";
                }
                // This connection's own commits do not change its data_version.
                known_version = -1;
            }
            const int version = store->data_version();
            if (version != known_version || store->today() != known_date) {
                update.snapshot = store->snapshot();
                known_version = version;
                known_date = update.snapshot->today;
            }
            last_warning.clear();
        } catch (const StoreError& error) {
            if (job.complete) {
                update.complete = std::move(job.complete);
                update.error = error.what();
            }
            if (last_warning != error.what()) {
                last_warning = error.what();
                update.sync_warning = last_warning;
            }
        } catch (const std::exception&) {
            if (job.complete) {
                update.complete = std::move(job.complete);
                update.error = "Could not open the Console Edition database.";
            }
            if (last_warning.empty()) {
                last_warning = "Could not open or refresh the Console Edition database.";
                update.sync_warning = last_warning;
            }
        }
        if (update.snapshot || update.complete || !update.sync_warning.empty()) publish(std::move(update));
        next_check = Clock::now() + 500ms;
    }
}

}
