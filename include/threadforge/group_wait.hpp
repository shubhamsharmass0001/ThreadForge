#pragma once

#include "threadforge/task.hpp"
#include "threadforge/thread_pool.hpp"

#include <utility>
#include <vector>

namespace threadforge {

/**
 * Convenience helper for submitting and synchronizing a group of tasks.
 */
template <typename R = void>
class TaskGroup {
  public:
    explicit TaskGroup(ThreadPool& pool) noexcept : pool_(pool) {}

    template <typename F, typename... Args>
    void add(F&& fn, Args&&... args) {
        handles_.push_back(pool_.submit(std::forward<F>(fn), std::forward<Args>(args)...));
    }

    template <typename F, typename... Args>
    void add_with_options(const TaskOptions& opts, F&& fn, Args&&... args) {
        handles_.push_back(
            pool_.submit_with_options(opts, std::forward<F>(fn), std::forward<Args>(args)...));
    }

    void wait_all() {
        for (auto& handle : handles_) {
            handle.wait();
        }
    }

    template <typename Rep, typename Period>
    bool wait_for_all(const std::chrono::duration<Rep, Period>& timeout) {
        const auto deadline = Clock::now() + std::chrono::duration_cast<Duration>(timeout);
        for (auto& handle : handles_) {
            if (handle.wait_until(deadline) == WaitResult::Timeout) {
                return false;
            }
        }
        return true;
    }

    void cancel_all() noexcept {
        for (auto& handle : handles_) {
            handle.cancel();
        }
    }

    auto get_all()
        requires(!std::is_void_v<R>)
    {
        std::vector<R> results;
        results.reserve(handles_.size());
        for (auto& handle : handles_) {
            results.push_back(handle.get());
        }
        handles_.clear();
        return results;
    }

    void get_all()
        requires(std::is_void_v<R>)
    {
        for (auto& handle : handles_) {
            handle.get();
        }
        handles_.clear();
    }

    std::size_t size() const noexcept { return handles_.size(); }

    bool empty() const noexcept { return handles_.empty(); }

    void clear() noexcept { handles_.clear(); }

  private:
    ThreadPool& pool_;
    std::vector<TaskHandle<R>> handles_;
};

} // namespace threadforge
