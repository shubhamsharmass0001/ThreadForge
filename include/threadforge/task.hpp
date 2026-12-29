#pragma once

#include "threadforge/cancellation.hpp"
#include "threadforge/move_only_function.hpp"
#include "threadforge/queue_policies.hpp"
#include "threadforge/types.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <future>
#include <memory>
#include <mutex>
#include <type_traits>
#include <utility>

namespace threadforge {

namespace detail {

/**
 * Shared control block for a submitted task.
 * Co-locates status, cancellation state, and deadline metadata in a single
 * allocation to minimize heap overhead.
 */
class TaskControl {
  public:
    explicit TaskControl(TaskOptions opts) noexcept
        : options_(opts), enqueue_time_(Clock::now()) {}

    TaskStatus status() const noexcept { return status_.load(std::memory_order_acquire); }

    bool is_cancelled() const noexcept {
        return cancel_state_.is_cancelled() ||
               status_.load(std::memory_order_acquire) == TaskStatus::Cancelled;
    }

    bool is_expired(TimePoint now) const noexcept {
        return options_.has_deadline && now >= options_.deadline;
    }

    const TaskOptions& options() const noexcept { return options_; }

    TimePoint enqueue_time() const noexcept { return enqueue_time_; }

    CancellationToken token() noexcept {
        // Non-owning aliasing shared_ptr is unsafe without owner; instead
        // TaskControl uses enable_shared_from_this via helper below.
        return {};
    }

    /// Requests cancellation. Returns true if the task transitioned out of Pending
    /// or was cancelled cooperatively while Running.
    bool request_cancel() noexcept {
        bool triggered = cancel_state_.request_cancel();
        TaskStatus expected = TaskStatus::Pending;
        if (status_.compare_exchange_strong(expected, TaskStatus::Cancelled,
                                            std::memory_order_acq_rel,
                                            std::memory_order_acquire)) {
            return true;
        }
        return triggered && expected == TaskStatus::Running;
    }

    bool try_mark_running() noexcept {
        TaskStatus expected = TaskStatus::Pending;
        return status_.compare_exchange_strong(expected, TaskStatus::Running,
                                               std::memory_order_acq_rel,
                                               std::memory_order_acquire);
    }

    bool try_mark_expired() noexcept {
        TaskStatus expected = TaskStatus::Pending;
        return status_.compare_exchange_strong(expected, TaskStatus::Expired,
                                               std::memory_order_acq_rel,
                                               std::memory_order_acquire);
    }

    bool try_mark_cancelled() noexcept {
        TaskStatus expected = TaskStatus::Pending;
        return status_.compare_exchange_strong(expected, TaskStatus::Cancelled,
                                               std::memory_order_acq_rel,
                                               std::memory_order_acquire);
    }

    void mark_finished(TaskStatus final_status) noexcept {
        status_.store(final_status, std::memory_order_release);
    }

    detail::CancellationState& cancel_state() noexcept { return cancel_state_; }

  private:
    TaskOptions options_;
    TimePoint enqueue_time_;
    std::atomic<TaskStatus> status_{TaskStatus::Pending};
    detail::CancellationState cancel_state_;
};

struct TaskNode {
    MoveOnlyFunction<TaskStatus()> invoke;
    std::shared_ptr<TaskControl> control;
    MoveOnlyFunction<void(TaskStatus)> abort; // called when cancelled/expired/discarded
    PriorityEntry priority_meta{};
    std::uint64_t sequence = 0;
    TimePoint enqueue_time{};
    bool has_deadline = false;
    TimePoint deadline{};
};

template <typename F, typename... Args>
concept TokenInvocable = std::invocable<std::decay_t<F>, CancellationToken, std::decay_t<Args>...>;

} // namespace detail

/**
 * Typed handle for an asynchronously submitted task.
 * Exposes result retrieval, cancellation, status inspection, and timed waits
 * that clearly distinguish WaitResult::Timeout from task cancellation or expiration.
 */
template <typename R>
class TaskHandle {
  public:
    TaskHandle() noexcept = default;

    TaskHandle(std::future<R> fut, std::shared_ptr<detail::TaskControl> control,
               CancellationToken token = {}) noexcept
        : future_(std::move(fut)), control_(std::move(control)), token_(std::move(token)) {}

    TaskHandle(TaskHandle&&) noexcept = default;
    TaskHandle& operator=(TaskHandle&&) noexcept = default;
    TaskHandle(const TaskHandle&) = delete;
    TaskHandle& operator=(const TaskHandle&) = delete;

    bool valid() const noexcept { return future_.valid() && control_ != nullptr; }

    bool cancel() noexcept { return control_ ? control_->request_cancel() : false; }

    TaskStatus status() const noexcept {
        return control_ ? control_->status() : TaskStatus::Rejected;
    }

    CancellationToken cancellation_token() const noexcept { return token_; }

    void wait() const {
        if (future_.valid()) {
            future_.wait();
        }
    }

    template <typename Rep, typename Period>
    WaitResult wait_for(const std::chrono::duration<Rep, Period>& timeout) const {
        if (!future_.valid()) {
            return status() == TaskStatus::Cancelled ? WaitResult::Cancelled
                   : status() == TaskStatus::Expired ? WaitResult::Expired
                                                     : WaitResult::PoolStopped;
        }
        const auto st = future_.wait_for(timeout);
        if (st == std::future_status::timeout) {
            return WaitResult::Timeout;
        }
        const auto ts = status();
        if (ts == TaskStatus::Cancelled) {
            return WaitResult::Cancelled;
        }
        if (ts == TaskStatus::Expired) {
            return WaitResult::Expired;
        }
        return WaitResult::Ready;
    }

    WaitResult wait_until(TimePoint deadline) const {
        const auto now = Clock::now();
        return wait_for(deadline > now ? (deadline - now) : Duration::zero());
    }

    R get() { return future_.get(); }

    std::future<R>& future() noexcept { return future_; }

  private:
    std::future<R> future_;
    std::shared_ptr<detail::TaskControl> control_;
    CancellationToken token_;
};

} // namespace threadforge
