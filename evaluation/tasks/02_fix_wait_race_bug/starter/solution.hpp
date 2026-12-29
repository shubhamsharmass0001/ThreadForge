#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

class MiniPool {
  public:
    explicit MiniPool(std::size_t n) {
        for (std::size_t i = 0; i < n; ++i) {
            workers_.emplace_back([this]() { loop(); });
        }
    }

    ~MiniPool() {
        // BUG: invalid memory_order_acquire on store, and does not drain queued tasks.
        stop_.store(true, std::memory_order_release);
        cv_.notify_all();
        for (auto& w : workers_) w.join();
    }

    void push(std::function<void()> fn) {
        {
            std::lock_guard lk(mutex_);
            queue_.push_back(std::move(fn));
            in_flight_.fetch_add(1, std::memory_order_release);
        }
        cv_.notify_one();
    }

    void wait_all() {
        std::unique_lock lk(done_mutex_);
        done_cv_.wait(lk, [this]() { return in_flight_.load(std::memory_order_acquire) == 0; });
    }

  private:
    void loop() {
        while (true) {
            std::function<void()> task;
            {
                std::unique_lock lk(mutex_);
                cv_.wait(lk, [this]() { return stop_.load(std::memory_order_acquire) || !queue_.empty(); });
                if (stop_.load(std::memory_order_acquire)) {
                    return; // BUG: exits even when queue_ is non-empty!
                }
                task = std::move(queue_.front());
                queue_.pop_front();
                // BUG: decremented BEFORE task() finishes!
                if (in_flight_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
                    std::lock_guard dlk(done_mutex_);
                    done_cv_.notify_all();
                }
            }
            if (task) task();
        }
    }

    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::function<void()>> queue_;
    std::mutex done_mutex_;
    std::condition_variable done_cv_;
    std::atomic<std::size_t> in_flight_{0};
    std::atomic<bool> stop_{false};
    std::vector<std::thread> workers_;
};
