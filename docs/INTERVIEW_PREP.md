# ThreadForge — Interview Preparation Questions & Answers

1. **Q: Why did `andreacasalino/Cpp-Thread-Pool`'s `wait()` have a concurrency bug?**
   **A:** It decremented `tasks_numb` right after popping a task from the queue, *before* executing `action()`. Any caller relying on `pool.wait()` to observe task side effects could proceed while workers were still running. ThreadForge tracks `in_flight_` (queued + executing) and decrements it only after task completion, exception handling, cancellation, or expiration, notifying `all_done_cv_` on the `1 -> 0` transition.

2. **Q: What was wrong with `keep_run.store(false, std::memory_order_acquire)`?**
   **A:** `memory_order_acquire` is invalid for atomic `store` operations under the C++ memory model (only `relaxed`, `release`, and `seq_cst` are valid). GCC 13 emits `-Winvalid-memory-model`, and under C++20 the qualified spelling `std::memory_order::memory_order_acquire` fails to compile altogether.

3. **Q: Explain the memory-ordering protocol of the Chase-Lev work-stealing deque.**
   **A:** `push()` writes the slot, executes a `release` fence, and increments `bottom_` (relaxed) so thieves observing the new `bottom_` see the initialized item. `pop()` decrements `bottom_`, executes a `seq_cst` fence, and reads `top_`; on the last element (`t == b`), it arbitrates against thieves via `top_.compare_exchange_strong`. `steal()` loads `top_` (acquire), executes a `seq_cst` fence, loads `bottom_` (acquire), reads the slot before CASing `top_`, preventing both lost items and duplicate execution.

4. **Q: Why keep `WorkStealing` as a separate policy instead of enabling it for `FIFO`, `LIFO`, and `Priority`?**
   **A:** Work-stealing decentralizes queues across workers and steals from the FIFO end while owners pop LIFO, which inherently breaks strict global FIFO/LIFO/Priority ordering. Separating policies preserves strict ordering guarantees when required and unlocks low-contention local execution when ordering is relaxed.

5. **Q: How do you prevent recursive fork-join deadlock in a fixed-size thread pool?**
   **A:** If workers block inside `std::future::get()` waiting for child tasks they submitted, all workers can become pinned while children sit in queues. ThreadForge provides `ThreadPool::await(TaskHandle<R>&)`, which detects via `thread_local` context that the caller is a worker of the same pool and cooperatively runs/steals queued tasks until the handle completes.

6. **Q: How do you avoid false sharing in a concurrent metrics collector and deque?**
   **A:** Group independent contended atomics onto separate `alignas(kCacheLineSize)` cache lines (64 B on x86-64/Linux ARM64, 128 B on Apple Silicon): e.g., `top_`, `bottom_`, and `buffer_` in the deque, and producer vs. completion vs. gauge vs. steal counters in `PoolMetrics`.

7. **Q: How do you distinguish waiting timeout from cancellation and deadline expiration?**
   **A:** `TaskOptions::deadline` sets an execution deadline checked by the worker before starting; expired tasks throw `TaskExpiredError` (`TaskStatus::Expired`). `TaskHandle::cancel()` sets `TaskStatus::Cancelled` (or triggers the cooperative `CancellationToken` if already running) and throws `TaskCancelledError`. `TaskHandle::wait_for(dur)` returns `WaitResult::Timeout` without modifying task state or cancelling execution.

8. **Q: Why does `shutdown(ShutdownMode::CancelQueued)` drain and abort leftover tasks instead of simply joining workers?**
   **A:** Simply joining while dropping unexecuted tasks destroys `std::promise` objects unfulfilled, causing `std::future_error(broken_promise)`. Explicitly calling `abort_node(..., TaskStatus::Cancelled)` fulfills every pending promise with `TaskCancelledError` and keeps metrics consistent.
