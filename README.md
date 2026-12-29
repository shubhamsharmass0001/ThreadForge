# ThreadForge — High-Performance Concurrent Task Scheduling Engine

A modern **C++20** concurrent task scheduling library engineered as an independent, production-oriented library.
ThreadForge preserves core FIFO, LIFO, and Priority scheduling with future-based result retrieval while adding a **lock-free Chase-Lev work-stealing scheduler**, **dynamic worker resizing**, **queued & cooperative task cancellation**, **deadlines/timeouts**, **priority aging**, **bounded queues with backpressure**, **48-byte SBO move-only callables**, **cache-line-padded lock-free telemetry**, a **GoogleTest/Google Benchmark suite**, and an **isolated AI coding benchmark module**.

---

## Architecture

```mermaid
flowchart TB
    P["Producers (External / Nested Workers)"]
    subgraph Engine["ThreadForge ThreadPool"]
        S["Submission API (submit / submit_with_options / enqueue / TaskGroup)"]
        BP["Bounded Queue Backpressure (Block / Reject / Throw / DiscardOldest)"]
        GQ["Centralized TaskQueue (FIFO / LIFO / Priority + Aging)"]
        subgraph WS["WorkStealing Policy"]
            D0["Worker 0 Chase-Lev Deque"]
            D1["Worker 1 Chase-Lev Deque"]
            DN["Worker N-1 Chase-Lev Deque"]
        end
        DR["Dynamic Resizing (min..max workers, cooldown, idle retirement)"]
        MT["Lock-Free PoolMetrics (64B/128B aligned atomics + 4096-sample latency ring)"]
    end
    W["Worker Pool (std::jthread + cancellation & deadline checks)"]

    P --> S
    S -->|"nested WS fast path"| D0
    S -->|"strict policies / external"| BP --> GQ
    GQ -->|"batch pull in WS"| W
    D0 -.->|"steal (top / FIFO)"| W
    D1 -.->|"steal (top / FIFO)"| W
    DN -.->|"steal (top / FIFO)"| W
    W -->|"pop (bottom / LIFO)"| D0
    DR --> W
    W --> MT
```

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md), [docs/OPTIMIZATIONS.md](docs/OPTIMIZATIONS.md), [docs/REFERENCE_ANALYSIS.md](docs/REFERENCE_ANALYSIS.md), and [docs/INTERVIEW_PREP.md](docs/INTERVIEW_PREP.md) for deep technical details.

---

## Key Features

- **Scheduling Policies:** `Fifo`, `Lifo`, `Priority` (monotonic sequence FIFO tie-breaker + optional priority aging), and separate `WorkStealing` (per-worker lock-free Chase-Lev deque with global injection queue and batch pulling).
- **Modern C++20 Ergonomics:** Move-only callables & return values (`std::unique_ptr`), argument forwarding, `std::invocable` concepts, `std::jthread`, `TaskHandle<R>`, `TaskGroup<R>`, cooperative `await()` for recursive fork-join workloads.
- **Reliability & Control:** Safe `wait_all()` barrier (tracks queued **and** executing tasks), `ShutdownMode::Drain` vs `ShutdownMode::CancelQueued` (zero silent `broken_promise`), bounded queue backpressure (`Block`, `Reject`, `Throw`, `DiscardOldest`), dynamic worker resizing (`min_workers`..`max_workers`).
- **Cancellation & Deadlines:** Queued cancellation, cooperative running cancellation via injected `CancellationToken`, pre-execution deadline expiration (`TaskExpiredError`), and distinct waiting timeouts (`WaitResult::Timeout`).
- **Runtime Observability:** Lock-free counters for submitted/completed/failed/cancelled/expired/rejected tasks, active/idle/peak workers, queue depth, steal attempts/successes, throughput, and P50/P95/P99 latency exported as JSON (`metrics().to_json()`).
- **AI Coding Benchmark Module:** 6 isolated C++20 systems challenges under `evaluation/` with separate `starter/`, `public_tests/`, `held_out_tests/`, and `reference_solution/`.

---

## Quick Start

### Build & Test (Linux / macOS / Windows)

```bash
# Linux / macOS
./scripts/build.sh Release
./scripts/build.sh asan      # AddressSanitizer + UBSan
./scripts/build.sh tsan      # ThreadSanitizer
```

```powershell
# Windows (PowerShell + Ninja + GCC/MSVC)
.\scripts\build.ps1 -BuildType Release
```

Optional reference repository benchmark comparison (never vendored into this repo):

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DTHREADFORGE_REFERENCE_REPO=/path/to/Cpp-Thread-Pool
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### Docker (AMD64 & ARM64)

```bash
docker build -t threadforge:latest .
docker run --rm -it threadforge:latest
```

---

## Usage Example

```cpp
#include <threadforge/threadforge.hpp>
#include <iostream>
#include <memory>

int main() {
    threadforge::PoolConfig cfg;
    cfg.policy = threadforge::SchedulingPolicy::WorkStealing;
    cfg.min_workers = 4;
    cfg.max_workers = 8;
    threadforge::ThreadPool pool(cfg);

    auto payload = std::make_unique<int>(41);
    auto handle = pool.submit([p = std::move(payload)](threadforge::CancellationToken tok) mutable {
        tok.throw_if_cancelled();
        *p += 1;
        return std::move(p);
    });

    std::cout << "Result: " << *handle.get() << "\n";
    pool.wait_all();
    std::cout << pool.metrics().to_json() << "\n";
}
```

---

## Verified Test Results

Executed locally on Windows 11 (12th Gen Intel Core i5-12400F, 6C/12T, 15.85 GB RAM, MSYS2 UCRT64 GCC 13.2.0, `-O3 -std=c++20 -Wall -Wextra -Wpedantic -Wconversion`):

- **GoogleTest / CTest:** `31 / 31` tests passed (`100%`, `1.24 s`).
- **Examples:** `example_basic`, `example_work_stealing` (`fib(30) = 832040`, 16/17 steals succeeded), and `example_cancellation` all executed cleanly.
- **AI Benchmark Validation (`evaluation/harness/validate_all.py`):** `6 / 6` tasks `[VALID]` (every `starter/` fails intended tests; every `reference_solution/` passes both public and held-out tests).

---

## Measured Benchmark Results

Environment: Intel Core i5-12400F (6C/12T), 15.85 GB RAM, GCC 13.2.0 `-O3`, 5 repeats (median reported) with warmup.
Raw data: [reports/benchmark_results.csv](reports/benchmark_results.csv), [reports/benchmark_results.json](reports/benchmark_results.json), [reports/gbench_results.json](reports/gbench_results.json).

### Best Measured Result per Workload

| Workload | Best Scheduler | Workers | Tasks | Elapsed (ms) | Throughput (tasks/s) | Speedup vs Seq | P99 (us) | Reference (same W) |
|----------|----------------|--------:|------:|-------------:|---------------------:|---------------:|---------:|-------------------:|
| `cpu_bound` | `ThreadForge_WorkStealing` | 8 | 10,000 | **3.70** | **2,700,148.5** | **6.55x** | 85.9 | 5.01 ms (1.35x faster) |
| `large_independent` | `ThreadForge_FIFO` | 16 | 500 | **1.79** | **279,080.2** | **11.39x** | 1,572.4 | 3.70 ms (2.07x faster) |
| `simulated_io` | `ThreadForge_WorkStealing` | 16 | 1,000 | **9.67** | **103,365.6** | **15.54x** | 9,245.7 | 12.89 ms (1.33x faster) |
| `uneven` | `ThreadForge_WorkStealing` | 4 | 10,000 | **4.20** | **2,381,009.1** | **3.39x** | 1,292.7 | 5.45 ms (1.30x faster) |
| `mixed` | `BasicCentralized` (`WS`: 5.80 ms) | 16 | 2,000 | **5.57** | **359,021.3** | **14.84x** | 5,209.8 | 8.77 ms (WS 1.51x faster) |
| `small_high_freq` | `Sequential` | 1 | 50,000 | **0.63** | **79,038,887.1** | **1.00x** | 0.1 | 16.13 ms |

### Google Benchmark Verification (`cpu_bound`, 10,000 tasks, `--benchmark_min_time=0.05s`)

| Benchmark | Real Time (ms) |
|-----------|---------------:|
| `BM_Sequential_CPU/10000` | 27.42 |
| `BM_ReferencePool_CPU/4/10000` | 9.10 |
| `BM_ThreadForge_CPU<Fifo>/4/10000` | 7.43 |
| `BM_BasicCentralized_CPU/4/10000` | 7.17 |
| `BM_ThreadForge_CPU<WorkStealing>/4/10000` | **6.93** |

### Before vs After Optimization Pass (Selected Highlights)

Optimizations applied after initial profiling:
1. Conditional `work_cv_.notify_one()` (only when `waiting_workers_ > 0` under `queue_mutex_`).
2. Skip `steady_clock::now()` and `observe_queue_depth()` when latency tracking, deadlines, and aging are disabled.
3. Batch-pull up to 8 tasks from `global_queue_` into a worker's local Chase-Lev deque in `WorkStealing` mode.
4. Replace `std::random_device` + `std::uniform_int_distribution` with `xorshift64` for victim selection.

| Configuration | Before (ms) | After (ms) | Improvement |
|---------------|------------:|-----------:|------------:|
| `cpu_bound`, `WorkStealing`, w=8 | 36.28 | **3.70** | **9.81x faster** |
| `cpu_bound`, `WorkStealing`, w=4 | 8.63 | **6.86** | **1.26x faster** |
| `cpu_bound`, `FIFO`, w=4 | 8.82 | **7.52** | **1.17x faster** |
| `cpu_bound`, `Priority`, w=4 | 24.11 | **14.73** | **1.64x faster** |
| `uneven`, `WorkStealing`, w=4 | 4.80 | **4.20** | **1.14x faster** |
| `small_high_freq`, `FIFO`, w=4 | 133.49 | **103.97** | **1.28x faster** |

### Honest Limitations & Observed Regressions

- **Ultra-fine-grained tasks (`small_high_freq`):** Sequential execution (0.63 ms) vastly outperforms all thread pools because synchronization overhead dominates ~13 ns tasks. The reference repo's busy-spinning lock avoids OS wakeup latency on hot micro-tasks (`24.49 ms` vs ThreadForge's `103.97 ms` at `w=4`), at the cost of burning 100% CPU when idle and suffering heavy degradation on oversubscribed `mixed`/`large_independent`/`simulated_io` workloads.
- **Oversubscription (16 workers on 6C/12T CPU):** CV-based wakeup contention degrades `cpu_bound` and `uneven` at `w=16` compared to `w=4`/`w=8`. Adding adaptive spin-then-park backoff is a clear next optimization.
- **Local sanitizer runs:** ASan/TSan/UBSan are configured in CMake and GitHub Actions (Linux Clang/GCC); MinGW UCRT64 on this Windows host lacks TSan/LSan runtime support.
- **Work-stealing memory reclamation:** Superseded Chase-Lev circular arrays are kept alive until pool destruction (`O(log max_depth)` growth overhead) rather than using hazard pointers.

---

## Original Repository Attribution

ThreadForge is an independent C++20 implementation inspired by the core concepts of [`andreacasalino/Cpp-Thread-Pool`](https://github.com/andreacasalino/Cpp-Thread-Pool) (commit `6dfe65a`). No `LICENSE` file was present in that repository at the time of analysis, so **no source code was copied or vendored**. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) and [LICENSE](LICENSE).
