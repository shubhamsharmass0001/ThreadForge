#pragma once

#include "threadforge/cancellation.hpp"
#include "threadforge/metrics.hpp"
#include "threadforge/move_only_function.hpp"
#include "threadforge/queue_policies.hpp"
#include "threadforge/task.hpp"
#include "threadforge/types.hpp"
#include "threadforge/work_stealing_deque.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace threadforge {

namespace detail {

/**
 * Portable RAII auto-joining thread wrapper matching std::jthread's joining
 * semantics without requiring Apple Clang's -fexperimental-library flag.
 */
class JoinableThread {
  public:
    JoinableThread() noexcept = default;

    template <typename F, typename... Args>
        requires(!std::is_same_v<std::decay_t<F>, JoinableThread>)
    explicit JoinableThread(F&& fn, Args&&... args)
        : thread_(std::forward<F>(fn), std::forward<Args>(args)...) {}

    JoinableThread(const JoinableThread&) = delete;
    JoinableThread& operator=(const JoinableThread&) = delete;
    JoinableThread(JoinableThread&& other) noexcept = default;

    JoinableThread& operator=(JoinableThread&& other) noexcept {
        if (this != &other) {
            join();
            thread_ = std::move(other.thread_);
        }
        return *this;
    }

    ~JoinableThread() { join(); }

    bool joinable() const noexcept { return thread_.joinable(); }

    void join() {
        if (thread_.joinable()) {
            thread_.join();
        }
    }

  private:
    std::thread thread_;
};

} // namespace detail

/**
 * High-performance C++20 concurrent task scheduling engine.
 *
 * Supports:
 *   - Strict FIFO, LIFO, Priority (stable + optional aging), and lock-free
 *     Chase-Lev WorkStealing scheduling policies.
 *   - Dynamic worker resizing (min_workers..max_workers) with idle retirement.
 *   - Bounded queues with configurable backpressure (Block/Reject/Throw/DiscardOldest).
 *   - Queued and cooperative running task cancellation.
 *   - Task deadlines/expiration and distinct waiting timeouts.
 *   - Move-only callables, arbitrary return types (including move-only), and
 *     exception propagation via std::future / TaskHandle.
 *   - Lock-free cache-line-aligned runtime metrics with P50/P95/P99 latency sampling.
 */
class ThreadPool {
  public:
    explicit ThreadPool(std::size_t worker_count,
                        SchedulingPolicy policy = SchedulingPolicy::Fifo);
    explicit ThreadPool(PoolConfig config = {});

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;
    ThreadPool(ThreadPool&&) = delete;
    ThreadPool& operator=(ThreadPool&&) = delete;

    ~ThreadPool();

    /// Submit a callable returning a TaskHandle<R>.
    /// If F accepts a CancellationToken as its first parameter, the task's
    /// cooperative CancellationToken is automatically injected.
    template <typename F, typename... Args>
    auto submit(F&& fn, Args&&... args) {
        return submit_with_options(TaskOptions{}, std::forward<F>(fn),
                                   std::forward<Args>(args)...);
    }

    /// Submit a callable with explicit priority and/or deadline options.
    template <typename F, typename... Args>
    auto submit_with_options(const TaskOptions& opts, F&& fn, Args&&... args) {
        if constexpr (detail::TokenInvocable<F, Args...>) {
            using R = std::invoke_result_t<std::decay_t<F>, CancellationToken,
                                           std::decay_t<Args>...>;
            return submit_impl<R, true>(opts, std::forward<F>(fn), std::forward<Args>(args)...);
        } else {
            static_assert(std::invocable<std::decay_t<F>, std::decay_t<Args>...>,
                          "Callable must be invocable with the provided arguments "
                          "(optionally preceded by CancellationToken)");
            using R = std::invoke_result_t<std::decay_t<F>, std::decay_t<Args>...>;
            return submit_impl<R, false>(opts, std::forward<F>(fn), std::forward<Args>(args)...);
        }
    }

    /// Convenience helper for prioritized submission.
    template <typename F, typename... Args>
    auto submit_priority(Priority priority, F&& fn, Args&&... args) {
        return submit_with_options(TaskOptions::with_priority(priority), std::forward<F>(fn),
                                   std::forward<Args>(args)...);
    }

    /// Lightweight fire-and-forget submission avoiding std::promise heap allocation.
    /// Returns false if rejected due to BackpressurePolicy::Reject or pool shutdown.
    template <typename F, typename... Args>
        requires std::invocable<std::decay_t<F>, std::decay_t<Args>...>
    bool enqueue(F&& fn, Args&&... args) {
        return enqueue_with_options(TaskOptions{}, std::forward<F>(fn),
                                    std::forward<Args>(args)...);
    }

    template <typename F, typename... Args>
        requires std::invocable<std::decay_t<F>, std::decay_t<Args>...>
    bool enqueue_with_options(const TaskOptions& opts, F&& fn, Args&&... args) {
        auto node = std::make_unique<detail::TaskNode>();
        if (config_.enable_latency_tracking || opts.has_deadline || config_.aging.enabled) {
            node->enqueue_time = Clock::now();
        }
        node->has_deadline = opts.has_deadline;
        node->deadline = opts.deadline;
        node->priority_meta.base_priority = opts.priority;
        node->priority_meta.enqueue_time = node->enqueue_time;

        auto bound_args = std::make_tuple(std::forward<Args>(args)...);
        node->invoke = [f = std::decay_t<F>(std::forward<F>(fn)),
                        tup = std::move(bound_args)]() mutable -> TaskStatus {
            try {
                std::apply(std::move(f), std::move(tup));
                return TaskStatus::Completed;
            } catch (...) {
                return TaskStatus::Failed;
            }
        };

        return push_node(std::move(node));
    }

    /// Try submitting with explicit options; returns std::nullopt if rejected by backpressure
    /// or pool stop (without throwing QueueFullError/PoolStoppedError).
    template <typename F, typename... Args>
    auto try_submit(const TaskOptions& opts, F&& fn, Args&&... args)
        -> std::optional<decltype(submit_with_options(opts, std::forward<F>(fn),
                                                      std::forward<Args>(args)...))> {
        try {
            return submit_with_options(opts, std::forward<F>(fn), std::forward<Args>(args)...);
        } catch (const QueueFullError&) {
            return std::nullopt;
        } catch (const PoolStoppedError&) {
            return std::nullopt;
        }
    }

    /// Wait for a specific TaskHandle and return its result.
    /// When called from a worker thread belonging to this pool, cooperatively executes
    /// or steals queued work while waiting to avoid recursive fork-join deadlock.
    template <typename R>
    R await(TaskHandle<R>& handle) {
        if (is_current_worker()) {
            while (handle.wait_for(std::chrono::nanoseconds(0)) == WaitResult::Timeout) {
                if (!try_help_one()) {
                    std::this_thread::yield();
                }
            }
        }
        return handle.get();
    }

    /// Block until every previously submitted task has finished executing.
    /// Safe against premature return (counts queued AND actively running tasks).
    /// When called from a worker thread belonging to this pool, cooperatively helps
    /// execute queued tasks to prevent fork-join self-deadlock.
    void wait_all();

    /// Wait up to timeout for all in-flight tasks to complete.
    /// Returns true if idle before timeout; does NOT cancel running tasks on timeout.
    template <typename Rep, typename Period>
    bool wait_for_all(const std::chrono::duration<Rep, Period>& timeout) {
        const auto deadline = Clock::now() + std::chrono::duration_cast<Duration>(timeout);
        if (is_current_worker()) {
            while (in_flight_.load(std::memory_order_acquire) != 0) {
                if (!try_help_one()) {
                    if (Clock::now() >= deadline) {
                        return false;
                    }
                    std::this_thread::yield();
                }
            }
            return true;
        }
        std::unique_lock lock(done_mutex_);
        return all_done_cv_.wait_until(lock, deadline, [this]() {
            return in_flight_.load(std::memory_order_acquire) == 0;
        });
    }

    /// Gracefully shut down the pool. Idempotent.
    void shutdown(ShutdownMode mode = ShutdownMode::Drain);

    /// Dynamically adjust worker count bounds (clamped to [1, max_capacity]).
    /// In WorkStealing mode, max_workers cannot exceed the initial configured max_workers.
    void resize(std::size_t new_min_workers, std::size_t new_max_workers);

    std::size_t worker_count() const noexcept;
    std::size_t queue_depth() const noexcept;
    std::size_t in_flight_count() const noexcept {
        return in_flight_.load(std::memory_order_acquire);
    }
    SchedulingPolicy policy() const noexcept { return config_.policy; }
    bool is_stopped() const noexcept { return stop_requested_.load(std::memory_order_acquire); }
    const PoolConfig& config() const noexcept { return config_; }

    MetricsSnapshot metrics() const;

  private:
    struct WorkerSlot {
        std::size_t index = 0;
        WorkStealingDeque<detail::TaskNode> deque;
        alignas(kCacheLineSize) std::atomic<bool> active{false};
        std::atomic<bool> retired{false};
        detail::JoinableThread thread;

        WorkerSlot(std::size_t idx, std::size_t deque_cap) : index(idx), deque(deque_cap) {}
    };

    template <typename R, bool TakesToken, typename F, typename... Args>
    TaskHandle<R> submit_impl(const TaskOptions& opts, F&& fn, Args&&... args) {
        auto control = std::make_shared<detail::TaskControl>(opts);
        // Aliasing shared_ptr shares ownership of TaskControl while exposing CancellationState.
        auto cancel_state = std::shared_ptr<detail::CancellationState>(control, &control->cancel_state());
        CancellationToken token(std::move(cancel_state));

        auto promise = std::make_shared<std::promise<R>>();
        auto future = promise->get_future();

        auto node = std::make_unique<detail::TaskNode>();
        node->control = control;
        node->enqueue_time = control->enqueue_time();
        node->has_deadline = opts.has_deadline;
        node->deadline = opts.deadline;
        node->priority_meta.base_priority = opts.priority;
        node->priority_meta.enqueue_time = node->enqueue_time;

        node->abort = [promise, control](TaskStatus reason) mutable {
            control->mark_finished(reason);
            if (reason == TaskStatus::Expired) {
                promise->set_exception(std::make_exception_ptr(TaskExpiredError()));
            } else {
                promise->set_exception(std::make_exception_ptr(TaskCancelledError()));
            }
        };

        auto bound_args = std::make_tuple(std::forward<Args>(args)...);
        if constexpr (TakesToken) {
            node->invoke = [f = std::decay_t<F>(std::forward<F>(fn)),
                            tup = std::move(bound_args), token, promise,
                            control]() mutable -> TaskStatus {
                return invoke_and_fulfill<R>(
                    [&]() -> R {
                        return std::apply(
                            [&](auto&&... a) -> R {
                                return std::invoke(f, token, std::forward<decltype(a)>(a)...);
                            },
                            std::move(tup));
                    },
                    *promise, *control);
            };
        } else {
            node->invoke = [f = std::decay_t<F>(std::forward<F>(fn)),
                            tup = std::move(bound_args), promise,
                            control]() mutable -> TaskStatus {
                return invoke_and_fulfill<R>(
                    [&]() -> R {
                        return std::apply(
                            [&](auto&&... a) -> R {
                                return std::invoke(f, std::forward<decltype(a)>(a)...);
                            },
                            std::move(tup));
                    },
                    *promise, *control);
            };
        }

        if (!push_node(std::move(node))) {
            control->mark_finished(TaskStatus::Rejected);
            if (config_.backpressure == BackpressurePolicy::Throw) {
                throw QueueFullError();
            }
            if (stop_requested_.load(std::memory_order_acquire)) {
                throw PoolStoppedError();
            }
            promise->set_exception(std::make_exception_ptr(QueueFullError()));
        }

        return TaskHandle<R>(std::move(future), std::move(control), std::move(token));
    }

    template <typename R, typename CallFn>
    static TaskStatus invoke_and_fulfill(CallFn&& call, std::promise<R>& promise,
                                         detail::TaskControl& control) {
        try {
            if constexpr (std::is_void_v<R>) {
                call();
                control.mark_finished(TaskStatus::Completed);
                promise.set_value();
            } else {
                R result = call();
                control.mark_finished(TaskStatus::Completed);
                promise.set_value(std::move(result));
            }
            return TaskStatus::Completed;
        } catch (const TaskCancelledError&) {
            if (control.is_cancelled()) {
                control.mark_finished(TaskStatus::Cancelled);
                promise.set_exception(std::current_exception());
                return TaskStatus::Cancelled;
            }
            control.mark_finished(TaskStatus::Failed);
            promise.set_exception(std::current_exception());
            return TaskStatus::Failed;
        } catch (...) {
            control.mark_finished(TaskStatus::Failed);
            promise.set_exception(std::current_exception());
            return TaskStatus::Failed;
        }
    }

    bool push_node(std::unique_ptr<detail::TaskNode> node);
    void execute_node(std::unique_ptr<detail::TaskNode> node, std::size_t worker_index);
    void finish_in_flight() noexcept;
    void abort_node(std::unique_ptr<detail::TaskNode> node, TaskStatus reason) noexcept;

    void worker_loop(std::size_t slot_index);
    std::unique_ptr<detail::TaskNode> fetch_task_work_stealing(std::size_t self_index,
                                                               std::uint64_t& rng_state);
    std::unique_ptr<detail::TaskNode> steal_from_others(std::size_t self_index,
                                                        std::uint64_t& rng_state);
    bool any_local_deque_non_empty() const noexcept;
    std::size_t total_local_deque_size() const noexcept;

    void maybe_scale_up_locked();
    void spawn_worker_locked(std::size_t slot_index);
    bool try_help_one();
    bool is_current_worker() const noexcept;

    PoolConfig config_;
    detail::TaskQueue<std::unique_ptr<detail::TaskNode>> global_queue_;
    mutable PoolMetrics metrics_;

    // Mutex guarding global_queue_, worker lifecycle, and shutdown transitions.
    mutable std::mutex queue_mutex_;
    std::condition_variable work_cv_;
    std::condition_variable not_full_cv_;

    // Separate mutex/CV for wait_all() to avoid contending with queue_mutex_.
    mutable std::mutex done_mutex_;
    std::condition_variable all_done_cv_;

    alignas(kCacheLineSize) std::atomic<std::uint64_t> sequence_counter_{0};
    alignas(kCacheLineSize) std::atomic<std::size_t> in_flight_{0};
    alignas(kCacheLineSize) std::atomic<std::size_t> global_queue_size_{0};
    alignas(kCacheLineSize) std::atomic<std::size_t> local_queue_size_{0};
    alignas(kCacheLineSize) std::atomic<std::size_t> waiting_workers_{0};
    alignas(kCacheLineSize) std::atomic<std::size_t> live_workers_{0};
    alignas(kCacheLineSize) std::atomic<bool> stop_requested_{false};
    std::atomic<bool> cancel_queued_on_stop_{false};
    std::atomic<bool> shutdown_started_{false};

    std::atomic<std::size_t> min_workers_{1};
    std::atomic<std::size_t> max_workers_{1};
    TimePoint last_scale_up_{};

    std::vector<std::unique_ptr<WorkerSlot>> slots_;
    std::vector<std::size_t> retired_slot_indices_;
};

} // namespace threadforge
