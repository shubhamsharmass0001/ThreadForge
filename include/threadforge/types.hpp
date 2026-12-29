#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>

namespace threadforge {

#if defined(__APPLE__) && defined(__aarch64__)
inline constexpr std::size_t kCacheLineSize = 128;
#else
inline constexpr std::size_t kCacheLineSize = 64;
#endif

using Priority = std::int32_t;
using Clock = std::chrono::steady_clock;
using TimePoint = Clock::time_point;
using Duration = Clock::duration;

enum class SchedulingPolicy : std::uint8_t {
    Fifo,
    Lifo,
    Priority,
    WorkStealing,
};

enum class BackpressurePolicy : std::uint8_t {
    Block,
    Reject,
    Throw,
    DiscardOldest,
};

enum class ShutdownMode : std::uint8_t {
    Drain,
    CancelQueued,
};

enum class TaskStatus : std::uint8_t {
    Pending,
    Running,
    Completed,
    Failed,
    Cancelled,
    Expired,
    Rejected,
};

enum class WaitResult : std::uint8_t {
    Ready,
    Timeout,
    Cancelled,
    Expired,
    PoolStopped,
};

class PoolError : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

class TaskCancelledError : public PoolError {
  public:
    explicit TaskCancelledError(const std::string& msg = "Task was cancelled") : PoolError(msg) {}
};

class TaskExpiredError : public PoolError {
  public:
    explicit TaskExpiredError(const std::string& msg = "Task deadline expired before execution")
        : PoolError(msg) {}
};

class QueueFullError : public PoolError {
  public:
    explicit QueueFullError(const std::string& msg = "Task queue reached capacity limit")
        : PoolError(msg) {}
};

class PoolStoppedError : public PoolError {
  public:
    explicit PoolStoppedError(const std::string& msg = "Thread pool is shutting down or stopped")
        : PoolError(msg) {}
};

struct AgingPolicy {
    bool enabled = false;
    std::chrono::milliseconds aging_interval{50};
    Priority boost_per_interval = 1;
    Priority max_boost = 100;
};

struct TaskOptions {
    Priority priority = 0;
    bool has_deadline = false;
    TimePoint deadline{};

    static TaskOptions with_priority(Priority p) {
        TaskOptions opts;
        opts.priority = p;
        return opts;
    }

    static TaskOptions with_deadline(TimePoint d, Priority p = 0) {
        TaskOptions opts;
        opts.priority = p;
        opts.has_deadline = true;
        opts.deadline = d;
        return opts;
    }

    template <typename Rep, typename Period>
    static TaskOptions with_timeout(std::chrono::duration<Rep, Period> timeout, Priority p = 0) {
        return with_deadline(Clock::now() + std::chrono::duration_cast<Duration>(timeout), p);
    }
};

struct PoolConfig {
    SchedulingPolicy policy = SchedulingPolicy::Fifo;
    std::size_t min_workers = 0; // 0 => defaults to max(1, hardware_concurrency)
    std::size_t max_workers = 0; // 0 => fixed size equal to min_workers
    std::size_t max_queue_size = 0; // 0 => unbounded
    BackpressurePolicy backpressure = BackpressurePolicy::Block;
    ShutdownMode shutdown_mode = ShutdownMode::Drain;
    std::chrono::milliseconds idle_timeout{500};
    std::size_t scale_up_threshold = 4; // queue depth per active worker trigger
    std::chrono::milliseconds scale_up_cooldown{5};
    std::size_t initial_deque_capacity = 256; // must be power of two >= 16
    AgingPolicy aging{};
    bool enable_latency_tracking = true;
};

struct MetricsSnapshot {
    std::uint64_t total_submitted = 0;
    std::uint64_t completed_tasks = 0;
    std::uint64_t failed_tasks = 0;
    std::uint64_t cancelled_tasks = 0;
    std::uint64_t expired_tasks = 0;
    std::uint64_t rejected_tasks = 0;

    std::size_t active_workers = 0;
    std::size_t idle_workers = 0;
    std::size_t current_workers = 0;
    std::size_t peak_workers = 0;

    std::size_t queue_depth = 0;
    std::size_t peak_queue_depth = 0;

    double avg_wait_time_ns = 0.0;
    double avg_exec_time_ns = 0.0;
    double p50_exec_time_ns = 0.0;
    double p95_exec_time_ns = 0.0;
    double p99_exec_time_ns = 0.0;
    double throughput_tasks_per_sec = 0.0;

    std::uint64_t steal_attempts = 0;
    std::uint64_t steal_successes = 0;

    double elapsed_seconds = 0.0;

    std::string to_json() const;
};

const char* to_string(SchedulingPolicy policy) noexcept;
const char* to_string(TaskStatus status) noexcept;
const char* to_string(WaitResult result) noexcept;

} // namespace threadforge
