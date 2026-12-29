#pragma once

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

class ShardedTaskPool {
  public:
    explicit ShardedTaskPool(std::size_t workers) : n_(workers == 0 ? 1 : workers) {
        shards_.reserve(n_);
        for (std::size_t i = 0; i < n_; ++i) {
            shards_.push_back(std::make_unique<Shard>());
        }
        threads_.reserve(n_);
        for (std::size_t i = 0; i < n_; ++i) {
            threads_.emplace_back([this, i]() { worker_loop(i); });
        }
    }

    ~ShardedTaskPool() {
        stop_.store(true, std::memory_order_release);
        for (auto& s : shards_) {
            std::lock_guard lk(s->mutex);
            s->cv.notify_all();
        }
        for (auto& t : threads_) {
            if (t.joinable()) t.join();
        }
    }

    void submit(std::function<void()> fn) {
        const std::size_t idx = next_shard_.fetch_add(1, std::memory_order_relaxed) % n_;
        in_flight_.fetch_add(1, std::memory_order_acq_rel);
        {
            std::lock_guard lk(shards_[idx]->mutex);
            shards_[idx]->queue.push_back(std::move(fn));
        }
        shards_[idx]->cv.notify_one();
    }

    void wait_all() {
        std::unique_lock lk(done_mutex_);
        done_cv_.wait(lk, [this]() { return in_flight_.load(std::memory_order_acquire) == 0; });
    }

  private:
    struct alignas(64) Shard {
        std::mutex mutex;
        std::condition_variable cv;
        std::deque<std::function<void()>> queue;
    };

    std::function<void()> try_steal(std::size_t self) {
        for (std::size_t k = 1; k < n_; ++k) {
            auto& victim = *shards_[(self + k) % n_];
            std::unique_lock lk(victim.mutex, std::try_to_lock);
            if (lk.owns_lock() && !victim.queue.empty()) {
                auto fn = std::move(victim.queue.back());
                victim.queue.pop_back();
                return fn;
            }
        }
        return nullptr;
    }

    void worker_loop(std::size_t self) {
        auto& own = *shards_[self];
        while (true) {
            std::function<void()> task;
            {
                std::lock_guard lk(own.mutex);
                if (!own.queue.empty()) {
                    task = std::move(own.queue.front());
                    own.queue.pop_front();
                }
            }
            if (!task) {
                task = try_steal(self);
            }
            if (!task) {
                std::unique_lock lk(own.mutex);
                own.cv.wait_for(lk, std::chrono::microseconds(200), [this, &own]() {
                    return stop_.load(std::memory_order_acquire) || !own.queue.empty();
                });
                if (!own.queue.empty()) {
                    task = std::move(own.queue.front());
                    own.queue.pop_front();
                } else if (stop_.load(std::memory_order_acquire)) {
                    // Drain check before exiting.
                    if (in_flight_.load(std::memory_order_acquire) == 0) {
                        return;
                    }
                    continue;
                }
            }
            if (task) {
                task();
                if (in_flight_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
                    std::lock_guard dlk(done_mutex_);
                    done_cv_.notify_all();
                }
            }
        }
    }

    std::size_t n_;
    std::vector<std::unique_ptr<Shard>> shards_;
    std::vector<std::thread> threads_;
    alignas(64) std::atomic<std::size_t> next_shard_{0};
    alignas(64) std::atomic<std::size_t> in_flight_{0};
    std::atomic<bool> stop_{false};
    std::mutex done_mutex_;
    std::condition_variable done_cv_;
};
