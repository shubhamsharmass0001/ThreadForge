# Task 04: Implement Queued & Cooperative Running Task Cancellation

Implement `CancellationSource`, `CancellationToken`, and `CancellableTaskState` in `solution.hpp`.

## Requirements
- `CancellationToken::is_cancelled() const noexcept`
- `CancellationToken::throw_if_cancelled() const` throws `TaskCancelledError` if cancelled.
- `CancellationSource::request_cancel() noexcept` returns `true` only on the first transition to cancelled and invokes registered callbacks once.
- `CancellationToken::on_cancel(std::function<void()> cb)` invokes `cb` immediately if already cancelled, else stores it until cancellation.
- `CancellableTaskState::try_start()`, `cancel()`, `finish_completed()`, and `status()` enforce atomic state transitions (`Pending -> Running -> Completed` or `Pending -> Cancelled` without ever starting a cancelled task).
