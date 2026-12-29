# ThreadForge Architecture

## High-Level Design

ThreadForge separates **submission/control**, **scheduling storage**, **worker execution**, and **telemetry** so each scheduling policy preserves its strict ordering semantics without penalizing the work-stealing fast path.

```mermaid
flowchart TB
    P["Producers (external threads / nested workers)"]
    subgraph Engine["ThreadPool Engine"]
        S["Submission Path (MoveOnlyFunction + optional TaskControl)"]
        BP["Bounded Queue Backpressure (Block / Reject / Throw / DiscardOldest)"]
        GQ["Global TaskQueue (FIFO / LIFO / Priority + Aging)"]
        subgraph WS["WorkStealing Policy (Per-Worker Deques)"]
            D0["Worker 0 Chase-Lev Deque"]
            D1["Worker 1 Chase-Lev Deque"]
            DN["Worker N-1 Chase-Lev Deque"]
        end
        DM["Dynamic Resizing Controller (min..max workers, cooldown, idle timeout)"]
        MT["Lock-Free Metrics (cache-line padded atomics + 4096-slot latency ring)"]
    end
    W["Worker Threads (std::jthread + cooperative cancellation/deadline check)"]

    P --> S
    S -->|"nested WS (unbounded)"| D0
    S -->|"external / strict policies"| BP --> GQ
    GQ --> W
    D0 -.->|"steal (top / FIFO)"| W
    D1 -.->|"steal (top / FIFO)"| W
    DN -.->|"steal (top / FIFO)"| W
    W -->|"pop (bottom / LIFO)"| D0
    DM --> W
    W --> MT
```

## Synchronization Design

| Component | Mechanism | Rationale |
|-----------|-----------|-----------|
| `global_queue_` | `std::mutex` + `std::condition_variable` (`work_cv_`) | Strict FIFO, LIFO, and Priority ordering with zero idle CPU spin |
| `not_full_cv_` | Separate producer wakeup CV | Only notified when bounded queue capacity is enabled |
| `all_done_cv_` | Separate `done_mutex_` + `in_flight_` atomic | `wait_all()` sleeps cleanly; `in_flight_` decrements only *after* task completion |
| `WorkStealingDeque<T>` | Chase-Lev lock-free deque (`acquire`/`release`/`seq_cst` fences) | Single-owner push/pop with concurrent thief steals; retired arrays kept alive until destruction |
| `waiting_workers_` handshake | Dekker-style `seq_cst` fence between local push and sleep check | Eliminates lost wakeups on nested `WorkStealing` submissions |
| `TaskControl` | Atomic state CAS (`Pending -> Running -> Completed/Failed/Cancelled/Expired`) | Guarantees a cancelled or expired task never starts executing |
| `PoolMetrics` | Cache-line-aligned (`64 B` / `128 B` on Apple Silicon) relaxed atomics | Zero lock contention and zero false sharing on hot path |

## Complexity Analysis

| Operation | FIFO | LIFO | Priority (no aging) | Priority (aging) | WorkStealing |
|-----------|------|------|---------------------|------------------|--------------|
| Push | O(1) | O(1) | O(log n) | O(log n) | O(1) amortized (owner) |
| Pop | O(1) | O(1) | O(log n) | O(log n) amortized (periodic O(n) reheap) | O(1) owner / O(W) steal scan |
| Discard Oldest | O(1) | O(1) | O(n) | O(n) | O(1) global |
| Metrics Snapshot | O(1) | O(1) | O(1) | O(1) | O(K log K), K ≤ 4096 |
| Space per Task | 1 `TaskNode` + inline SBO | same | same | same | same |

## Avoiding Recursive Fork-Join Deadlocks

In divide-and-conquer workloads, calling `std::future::get()` directly from a worker thread can pin all workers while child tasks wait in queues. ThreadForge provides `ThreadPool::await(TaskHandle<R>&)`, which checks `is_current_worker()` and cooperatively executes or steals queued tasks via `try_help_one()` until the awaited task completes.
