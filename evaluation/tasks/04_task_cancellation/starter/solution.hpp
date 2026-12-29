#pragma once

#include <atomic>
#include <functional>
#include <stdexcept>

struct TaskCancelledError : std::runtime_error {
    TaskCancelledError() : std::runtime_error("Task cancelled") {}
};

enum class TaskState { Pending, Running, Completed, Cancelled };

class CancellationToken {
  public:
    bool is_cancelled() const noexcept { return false; }
    void throw_if_cancelled() const {}
    void on_cancel(std::function<void()> /*cb*/) const {}
};

class CancellationSource {
  public:
    CancellationToken token() const noexcept { return {}; }
    bool request_cancel() noexcept { return false; }
    bool is_cancelled() const noexcept { return false; }
};

class CancellableTaskState {
  public:
    bool try_start() noexcept { return true; }
    bool cancel() noexcept { return false; }
    void finish_completed() noexcept {}
    TaskState status() const noexcept { return TaskState::Pending; }
    CancellationToken token() const noexcept { return {}; }
};
