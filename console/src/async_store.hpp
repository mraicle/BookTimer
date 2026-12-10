#pragma once

#include "store.hpp"

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

namespace booktimer {

class AsyncStore {
public:
    using Action = std::function<int(Store&)>;
    using Completion = std::function<void(int, const std::string&)>;

    struct Update {
        std::optional<Snapshot> snapshot;
        Completion complete;
        int value = 0;
        std::string error;
        std::string sync_warning;
    };

    AsyncStore(StoreOptions options, std::function<void()> wake);
    void submit(Action action, Completion complete);
    std::deque<Update> take_updates();

private:
    struct Job { Action action; Completion complete; };
    std::mutex mutex_;
    std::condition_variable_any ready_;
    std::deque<Job> jobs_;
    std::deque<Update> updates_;
    StoreOptions options_;
    std::function<void()> wake_;
    std::jthread worker_;

    void publish(Update update);
    void run(std::stop_token stop);
};

}
