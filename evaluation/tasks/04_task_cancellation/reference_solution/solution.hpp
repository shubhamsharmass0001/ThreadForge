#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <vector>

struct TaskCancelledError : std::runtime_error {
    TaskCancelledError() : std::runtime_error("Task cancelled") {}
};

enum class TaskState { Pending, Running, Completed, Cancelled };

struct CancelShared {
    std::atomic<bool> cancelled{false};
    std::mutex mutex;
    std::vector<std::function<void()>> callbacks;

    bool request_cancel() noexcept {
        bool expected = false;
        if (!cancelled.compare_exchange_strong(expected, true, std::memory_order_acq_rel,
                                               std::memory_order_acquire)) {
            return false;
        }
        std::vector<std::function<void()>> run;
        {
            std::lock_guard lk(mutex);
            run.swap(callbacks);
        }
        for (auto& cb : run) {
            if (cb) {
                try { cb(); } catch (...) {}
            }
        }
        return true;
    }

    void add_callback(std::function<void()> cb) {
        if (!cb) return;
        bool now = false;
        {
            std::lock_guard lk(mutex);
            if (cancelled.load(std::memory_order_acquire)) {
                now = true;
            } else {
                callbacks.push_back(std::move(cb));
            }
        }
        if (now) {
            try { cb(); } catch (...) {}
        }
    }
};

class CancellationToken {
  public:
    CancellationToken() = default;
    explicit CancellationToken(std::shared_ptr<CancelShared> s) : state_(std::move(s)) {}
    bool is_cancelled() const noexcept { return state_ && state_->cancelled.load(std::memory_order_acquire); }
    void throw_if_cancelled() const {
        if (is_cancelled()) throw TaskCancelledError();
    }
    void on_cancel(std::function<void()> cb) const {
        if (state_) state_->add_callback(std::move(cb));
    }

  private:
    std::shared_ptr<CancelShared> state_;
};

class CancellationSource {
  public:
    CancellationSource() : state_(std::make_shared<CancelShared>()) {}
    CancellationToken token() const noexcept { return CancellationToken(state_); }
    bool request_cancel() noexcept { return state_->request_cancel(); }
    bool is_cancelled() const noexcept { return state_->cancelled.load(std::memory_order_acquire); }

  private:
    std::shared_ptr<CancelShared> state_;
};

class CancellableTaskState {
  public:
    bool try_start() noexcept {
        TaskState expected = TaskState::Pending;
        return status_.compare_exchange_strong(expected, TaskState::Running,
                                               std::memory_order_acq_rel, std::memory_order_acquire);
    }
    bool cancel() noexcept {
        const bool triggered = source_.request_cancel();
        TaskState expected = TaskState::Pending;
        if (status_.compare_exchange_strong(expected, TaskState::Cancelled,
                                            std::memory_order_acq_rel, std::memory_order_acquire)) {
            return true;
        }
        return triggered && expected == TaskState::Running;
    }
    void finish_completed() noexcept { status_.store(TaskState::Completed, std::memory_order_release); }
    TaskState status() const noexcept { return status_.load(std::memory_order_acquire); }
    CancellationToken token() const noexcept { return source_.token(); }

  private:
    std::atomic<TaskState> status_{TaskState::Pending};
    CancellationSource source_;
};
