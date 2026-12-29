#pragma once

#include "threadforge/types.hpp"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

namespace threadforge {

namespace detail {

class CancellationState {
  public:
    bool request_cancel() noexcept;

    bool is_cancelled() const noexcept { return cancelled_.load(std::memory_order_acquire); }

    void register_callback(std::function<void()> callback);

  private:
    std::atomic<bool> cancelled_{false};
    std::mutex mutex_;
    std::vector<std::function<void()>> callbacks_;
};

} // namespace detail

/**
 * Lightweight, copyable handle passed to tasks for cooperative cancellation.
 */
class CancellationToken {
  public:
    CancellationToken() noexcept = default;

    explicit CancellationToken(std::shared_ptr<detail::CancellationState> state) noexcept
        : state_(std::move(state)) {}

    bool is_cancelled() const noexcept { return state_ != nullptr && state_->is_cancelled(); }

    void throw_if_cancelled() const {
        if (is_cancelled()) {
            throw TaskCancelledError();
        }
    }

    void on_cancel(std::function<void()> callback) const {
        if (state_) {
            state_->register_callback(std::move(callback));
        }
    }

    explicit operator bool() const noexcept { return state_ != nullptr; }

  private:
    std::shared_ptr<detail::CancellationState> state_;
};

/**
 * Owner object that triggers cancellation for all associated CancellationTokens.
 */
class CancellationSource {
  public:
    CancellationSource() : state_(std::make_shared<detail::CancellationState>()) {}

    CancellationToken token() const noexcept { return CancellationToken(state_); }

    bool request_cancel() noexcept { return state_ ? state_->request_cancel() : false; }

    bool is_cancelled() const noexcept { return state_ != nullptr && state_->is_cancelled(); }

    std::shared_ptr<detail::CancellationState> shared_state() const noexcept { return state_; }

  private:
    std::shared_ptr<detail::CancellationState> state_;
};

} // namespace threadforge
