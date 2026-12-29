# ThreadForge Optimization Decisions & Engineering Trade-offs

1. **Condition Variables over Busy-Spinning**
   - *Reference issue:* `Cpp-Thread-Pool` spins 100% CPU in both `workerLoop()` and `wait()`, plus uses a non-TTAS `compare_exchange_strong` spinlock with no CPU pause hint.
   - *Decision:* Sleep idle workers on `std::condition_variable` and sleep `wait_all()` callers on a dedicated `done_mutex_`/`all_done_cv_`.
   - *Trade-off:* Slightly higher wakeup latency from deep sleep (microseconds) versus dramatically lower CPU burn and thermal throttling on real multi-tenant machines.

2. **Separate Lock-Free Work-Stealing Policy**
   - *Decision:* Keep `FIFO`, `LIFO`, and `Priority` on a centralized strict queue, and expose `WorkStealing` as a distinct policy backed by per-worker Chase-Lev deques.
   - *Rationale:* Preserves strict global ordering guarantees where callers depend on them while removing global lock contention for fork-join and nested workloads.
   - *Memory reclamation trade-off:* Superseded circular arrays in `WorkStealingDeque` are retained in `owned_arrays_` until pool destruction rather than using hazard pointers or epoch-based reclamation. Total overhead is strictly bounded by `O(log max_depth)` allocations and eliminates UAF races cleanly with zero per-steal reclamation overhead.

3. **48-Byte SBO `MoveOnlyFunction<R(Args...)>`**
   - *Decision:* Custom move-only type-erased wrapper with `InlineCapacity = 48` and `alignas(std::max_align_t)`.
   - *Benefit:* Accepts move-only captures (`std::unique_ptr`, `std::packaged_task`) and eliminates per-task callable heap allocations for typical lambdas.

4. **Fire-and-Forget `enqueue()` Path**
   - *Benefit:* Skips `std::promise<R>` and `TaskControl` shared-state heap allocations when callers synchronize via `wait_all()` or external primitives.

5. **Cache-Line Padding (`64 B` x86-64/ARM64, `128 B` Apple Silicon)**
   - *Decision:* `alignas(kCacheLineSize)` separates `top_`, `bottom_`, `buffer_` in `WorkStealingDeque`, hot atomic indices in `ThreadPool`, and producer/completion/gauge/steal/latency blocks in `PoolMetrics`.
   - *Why not `std::hardware_destructive_interference_size` directly?* Avoids GCC `-Winterference-size` ABI instability warnings across compiler versions while still matching architectural cache-line sizes.

6. **Fixed-Capacity Latency Ring Buffer (4096 Samples)**
   - *Benefit:* Zero heap allocations and zero mutexes during task execution; percentile sorting happens exclusively in cold-path `metrics()`.
   - *Trade-off:* P50/P95/P99 reflect a sliding window of the most recent 4096 tasks rather than an exact unbounded HDR histogram.

7. **Safe Dynamic Resizing via Pre-Allocated Slot Array**
   - *Decision:* Pre-allocate `max_workers` `WorkerSlot` objects at construction so concurrent thieves in `WorkStealing` mode can index `slots_` without locks or vector reallocation races.
   - *Trade-off:* Bounded `O(max_workers)` memory up front in exchange for lock-free thief indexing and safe idle worker retirement with drain-before-exit.
