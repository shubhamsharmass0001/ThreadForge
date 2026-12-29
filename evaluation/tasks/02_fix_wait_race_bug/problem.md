# Task 02: Fix Premature `wait()` Barrier & Atomic Memory Order Bug

The mini thread pool in `starter/solution.hpp` contains two classic concurrency bugs inspired by the reference repository analysis:

1. `in_flight_` is decremented immediately when popping a task rather than after the task finishes executing, so `wait_all()` can return while tasks are still running.
2. The destructor stores `stop_` using invalid `std::memory_order_acquire` instead of release/seq_cst ordering, and drops queued tasks without executing them.

## Requirements
- `wait_all()` must not return until every submitted task has completed execution (including side effects).
- Destructor must use valid atomic memory ordering and drain all queued tasks cleanly.
- No busy-waiting loops; use `std::condition_variable`.
