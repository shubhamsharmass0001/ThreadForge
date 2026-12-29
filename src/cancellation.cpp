#include "threadforge/cancellation.hpp"

namespace threadforge::detail {

bool CancellationState::request_cancel() noexcept {
    bool expected = false;
    if (!cancelled_.compare_exchange_strong(expected, true, std::memory_order_acq_rel,
                                             std::memory_order_acquire)) {
        return false;
    }

    std::vector<std::function<void()>> to_run;
    {
        std::lock_guard lock(mutex_);
        to_run.swap(callbacks_);
    }

    for (auto& cb : to_run) {
        if (cb) {
            try {
                cb();
            } catch (...) {
                // Cancellation callbacks must not throw out of request_cancel().
            }
        }
    }
    return true;
}

void CancellationState::register_callback(std::function<void()> callback) {
    if (!callback) {
        return;
    }
    bool run_immediately = false;
    {
        std::lock_guard lock(mutex_);
        if (cancelled_.load(std::memory_order_acquire)) {
            run_immediately = true;
        } else {
            callbacks_.push_back(std::move(callback));
        }
    }
    if (run_immediately) {
        try {
            callback();
        } catch (...) {
        }
    }
}

} // namespace threadforge::detail
