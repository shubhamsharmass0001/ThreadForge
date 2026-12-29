#pragma once

#include "threadforge/types.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace threadforge {

/**
 * Lock-free runtime metrics collector with cache-line separation between
 * producer, completion, gauge, and work-stealing counters to prevent false sharing.
 *
 * Execution latency percentiles (P50/P95/P99) are computed from a fixed-capacity
 * ring buffer on snapshot() calls with zero heap allocations on the hot path.
 */
class PoolMetrics {
  public:
    static constexpr std::size_t kLatencySampleCapacity = 4096;
    static constexpr std::size_t kLatencySampleMask = kLatencySampleCapacity - 1;

    explicit PoolMetrics(bool track_latency = true) noexcept
        : track_latency_(track_latency), start_time_(Clock::now()) {
        for (auto& sample : exec_samples_) {
            sample.store(0, std::memory_order_relaxed);
        }
    }

    void reset_clock() noexcept { start_time_ = Clock::now(); }

    void on_submitted() noexcept { total_submitted_.fetch_add(1, std::memory_order_relaxed); }

    void on_rejected() noexcept { rejected_tasks_.fetch_add(1, std::memory_order_relaxed); }

    void on_cancelled() noexcept { cancelled_tasks_.fetch_add(1, std::memory_order_relaxed); }

    void on_expired() noexcept { expired_tasks_.fetch_add(1, std::memory_order_relaxed); }

    void on_completed(std::uint64_t wait_ns, std::uint64_t exec_ns) noexcept {
        completed_tasks_.fetch_add(1, std::memory_order_relaxed);
        record_latency(wait_ns, exec_ns);
    }

    void on_failed(std::uint64_t wait_ns, std::uint64_t exec_ns) noexcept {
        failed_tasks_.fetch_add(1, std::memory_order_relaxed);
        record_latency(wait_ns, exec_ns);
    }

    void on_steal_attempt() noexcept { steal_attempts_.fetch_add(1, std::memory_order_relaxed); }

    void on_steal_success() noexcept { steal_successes_.fetch_add(1, std::memory_order_relaxed); }

    void on_worker_started() noexcept {
        const auto cur = current_workers_.fetch_add(1, std::memory_order_relaxed) + 1;
        update_max(peak_workers_, cur);
    }

    void on_worker_stopped() noexcept { current_workers_.fetch_sub(1, std::memory_order_relaxed); }

    void on_worker_active() noexcept { active_workers_.fetch_add(1, std::memory_order_relaxed); }

    void on_worker_idle() noexcept { active_workers_.fetch_sub(1, std::memory_order_relaxed); }

    void observe_queue_depth(std::size_t depth) noexcept { update_max(peak_queue_depth_, depth); }

    MetricsSnapshot snapshot(std::size_t current_queue_depth) const;

  private:
    void record_latency(std::uint64_t wait_ns, std::uint64_t exec_ns) noexcept {
        if (!track_latency_) {
            return;
        }
        total_wait_ns_.fetch_add(wait_ns, std::memory_order_relaxed);
        total_exec_ns_.fetch_add(exec_ns, std::memory_order_relaxed);
        const auto idx = latency_samples_count_.fetch_add(1, std::memory_order_relaxed);
        exec_samples_[idx & kLatencySampleMask].store(exec_ns, std::memory_order_relaxed);
    }

    static void update_max(std::atomic<std::size_t>& target, std::size_t value) noexcept {
        std::size_t prev = target.load(std::memory_order_relaxed);
        while (value > prev &&
               !target.compare_exchange_weak(prev, value, std::memory_order_relaxed,
                                             std::memory_order_relaxed)) {
        }
    }

    const bool track_latency_;
    TimePoint start_time_;

    // Producer-contended cache line
    alignas(kCacheLineSize) std::atomic<std::uint64_t> total_submitted_{0};
    std::atomic<std::uint64_t> rejected_tasks_{0};

    // Completion-contended cache line
    alignas(kCacheLineSize) std::atomic<std::uint64_t> completed_tasks_{0};
    std::atomic<std::uint64_t> failed_tasks_{0};
    std::atomic<std::uint64_t> cancelled_tasks_{0};
    std::atomic<std::uint64_t> expired_tasks_{0};

    // Worker gauge cache line
    alignas(kCacheLineSize) std::atomic<std::size_t> active_workers_{0};
    std::atomic<std::size_t> current_workers_{0};
    std::atomic<std::size_t> peak_workers_{0};
    std::atomic<std::size_t> peak_queue_depth_{0};

    // Work-stealing cache line
    alignas(kCacheLineSize) std::atomic<std::uint64_t> steal_attempts_{0};
    std::atomic<std::uint64_t> steal_successes_{0};

    // Latency accumulator cache line
    alignas(kCacheLineSize) std::atomic<std::uint64_t> total_wait_ns_{0};
    std::atomic<std::uint64_t> total_exec_ns_{0};
    std::atomic<std::uint64_t> latency_samples_count_{0};

    alignas(kCacheLineSize) std::array<std::atomic<std::uint64_t>, kLatencySampleCapacity>
        exec_samples_{};
};

} // namespace threadforge
