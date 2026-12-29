#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace threadforge::bench {

/**
 * Simple centralized baseline thread pool using a single mutex, std::deque,
 * std::function<void()>, and std::condition_variable (no SBO MoveOnlyFunction,
 * no work-stealing, no cache-line padding). Used purely for apples-to-apples
 * benchmark comparisons against ThreadForge schedulers.
 */
class BasicCentralizedPool {
  public:
    explicit BasicCentralizedPool(std::size_t worker_count) {
        workers_.reserve(worker_count);
        for (std::size_t i = 0; i < worker_count; ++i) {
            workers_.emplace_back([this]() {
                while (true) {
                    std::function<void()> task;
                    {
                        std::unique_lock lock(mutex_);
                        cv_.wait(lock, [this]() { return stop_ || !queue_.empty(); });
                        if (stop_ && queue_.empty()) {
                            return;
                        }
                        task = std::move(queue_.front());
                        queue_.pop_front();
                    }
                    task();
                    if (in_flight_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
                        std::lock_guard done_lock(done_mutex_);
                        done_cv_.notify_all();
                    }
                }
            });
        }
    }

    ~BasicCentralizedPool() {
        {
            std::lock_guard lock(mutex_);
            stop_ = true;
        }
        cv_.notify_all();
        for (auto& w : workers_) {
            if (w.joinable()) {
                w.join();
            }
        }
    }

    void enqueue(std::function<void()> fn) {
        in_flight_.fetch_add(1, std::memory_order_acq_rel);
        {
            std::lock_guard lock(mutex_);
            queue_.push_back(std::move(fn));
        }
        cv_.notify_one();
    }

    void wait_all() {
        std::unique_lock lock(done_mutex_);
        done_cv_.wait(lock, [this]() { return in_flight_.load(std::memory_order_acquire) == 0; });
    }

  private:
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::function<void()>> queue_;
    bool stop_ = false;

    std::mutex done_mutex_;
    std::condition_variable done_cv_;
    std::atomic<std::size_t> in_flight_{0};

    std::vector<std::thread> workers_;
};

} // namespace threadforge::bench
