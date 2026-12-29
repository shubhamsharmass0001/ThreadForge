#include "threadforge/metrics.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace threadforge {

namespace {

double percentile(const std::vector<std::uint64_t>& sorted, double p) {
    if (sorted.empty()) {
        return 0.0;
    }
    const double idx = p * static_cast<double>(sorted.size() - 1);
    const auto lo = static_cast<std::size_t>(std::floor(idx));
    const auto hi = static_cast<std::size_t>(std::ceil(idx));
    if (lo == hi) {
        return static_cast<double>(sorted[lo]);
    }
    const double frac = idx - static_cast<double>(lo);
    return static_cast<double>(sorted[lo]) * (1.0 - frac) + static_cast<double>(sorted[hi]) * frac;
}

} // namespace

MetricsSnapshot PoolMetrics::snapshot(std::size_t current_queue_depth) const {
    MetricsSnapshot s;
    s.total_submitted = total_submitted_.load(std::memory_order_relaxed);
    s.completed_tasks = completed_tasks_.load(std::memory_order_relaxed);
    s.failed_tasks = failed_tasks_.load(std::memory_order_relaxed);
    s.cancelled_tasks = cancelled_tasks_.load(std::memory_order_relaxed);
    s.expired_tasks = expired_tasks_.load(std::memory_order_relaxed);
    s.rejected_tasks = rejected_tasks_.load(std::memory_order_relaxed);

    s.current_workers = current_workers_.load(std::memory_order_relaxed);
    s.active_workers = std::min(active_workers_.load(std::memory_order_relaxed), s.current_workers);
    s.idle_workers = s.current_workers > s.active_workers ? s.current_workers - s.active_workers : 0;
    s.peak_workers = peak_workers_.load(std::memory_order_relaxed);

    s.queue_depth = current_queue_depth;
    s.peak_queue_depth = std::max(peak_queue_depth_.load(std::memory_order_relaxed), current_queue_depth);

    s.steal_attempts = steal_attempts_.load(std::memory_order_relaxed);
    s.steal_successes = steal_successes_.load(std::memory_order_relaxed);

    const auto now = Clock::now();
    s.elapsed_seconds =
        std::chrono::duration<double>(now > start_time_ ? now - start_time_ : Duration::zero())
            .count();

    const std::uint64_t finished = s.completed_tasks + s.failed_tasks;
    if (s.elapsed_seconds > 0.0) {
        s.throughput_tasks_per_sec = static_cast<double>(finished) / s.elapsed_seconds;
    }

    if (track_latency_) {
        const std::uint64_t sample_count = latency_samples_count_.load(std::memory_order_relaxed);
        if (sample_count > 0) {
            s.avg_wait_time_ns = static_cast<double>(total_wait_ns_.load(std::memory_order_relaxed)) /
                                 static_cast<double>(sample_count);
            s.avg_exec_time_ns = static_cast<double>(total_exec_ns_.load(std::memory_order_relaxed)) /
                                 static_cast<double>(sample_count);

            const std::size_t n = std::min<std::size_t>(sample_count, kLatencySampleCapacity);
            std::vector<std::uint64_t> values;
            values.reserve(n);
            for (std::size_t i = 0; i < n; ++i) {
                values.push_back(exec_samples_[i].load(std::memory_order_relaxed));
            }
            std::sort(values.begin(), values.end());
            s.p50_exec_time_ns = percentile(values, 0.50);
            s.p95_exec_time_ns = percentile(values, 0.95);
            s.p99_exec_time_ns = percentile(values, 0.99);
        }
    }

    return s;
}

} // namespace threadforge
