# ThreadForge Implementation Checklist

## Phase 1 — Repository Analysis
- [x] Clone `andreacasalino/Cpp-Thread-Pool` (commit `6dfe65a`)
- [x] Analyze architecture, data structures, synchronization, scheduling, build, samples, tests
- [x] Document bugs, bottlenecks, concurrency issues (including C++20 compile failure & GCC 13 `-Winvalid-memory-model`) in `docs/REFERENCE_ANALYSIS.md`
- [x] Check license status and record attribution in `THIRD_PARTY_NOTICES.md`

## Phase 2 — Core Functionality
- [x] `include/threadforge/types.hpp` (policies, enums, config, cache-line constants, errors)
- [x] `include/threadforge/move_only_function.hpp` (48-byte SBO move-only callable wrapper)
- [x] `include/threadforge/cancellation.hpp` (`CancellationSource`, `CancellationToken`, cooperative stop)
- [x] `include/threadforge/task.hpp` (`TaskHandle<R>`, `TaskOptions`, `TaskStatus`, `WaitResult`)
- [x] `include/threadforge/queue_policies.hpp` (FIFO, LIFO, Priority with stable tie-break & aging)
- [x] `include/threadforge/group_wait.hpp` (`TaskGroup`)
- [x] `include/threadforge/thread_pool.hpp` (core C++20 pool, RAII `std::jthread`, future retrieval, move-only support, exception propagation, graceful shutdown, cooperative `await()`)
- [x] `src/thread_pool.cpp`, `src/types.cpp`, `src/cancellation.cpp`, `src/metrics.cpp`

## Phase 3 — Advanced Features & Optimizations
- [x] `include/threadforge/work_stealing_deque.hpp` (lock-free Chase-Lev deque with dynamic resize)
- [x] Separate `WorkStealing` scheduling policy with local nested push, batch global pull, & `xorshift64` victim stealing
- [x] Dynamic thread pool resizing (`min_workers`/`max_workers`, cooldown, safe idle retirement)
- [x] Task cancellation (queued + cooperative running)
- [x] Task deadlines & waiting timeouts (expired vs timeout vs cancelled)
- [x] Priority aging policy to prevent starvation
- [x] Bounded queues & backpressure (`Block`, `Reject`, `Throw`, `DiscardOldest`)
- [x] Cache-line alignment (64 B / 128 B Apple Silicon) to avoid false sharing
- [x] `include/threadforge/metrics.hpp` (lock-free atomics, latency sampling P50/P95/P99, steal stats, JSON export)
- [x] Profiled before-and-after optimization pass (conditional CV notify, gated clock sampling, WS batch pull, `xorshift64`)

## Phase 4 — Automated Testing
- [x] GoogleTest + CTest integration via CMake (`FetchContent`)
- [x] Core scheduling, ordering, stability, exception, move-only tests
- [x] Cancellation, deadline, timeout, priority aging / starvation tests
- [x] Dynamic resizing, bounded queue backpressure, shutdown tests
- [x] Work-stealing, uneven load, nested submission, recursive fork-join `await()` tests
- [x] Stress, concurrent submission, repeated init/destroy, metrics tests
- [x] ASan, TSan, UBSan CMake options & Linux CI jobs
- [x] Built & passed all **31/31** tests locally (1.24 s)

## Phase 5 — Performance Benchmarking
- [x] Google Benchmark C++ suite (`benchmarks/bench_threadforge.cpp`)
- [x] Structured CSV/JSON benchmark runner (`benchmarks/bench_report.cpp`)
- [x] C++17 reference adapter (`benchmarks/reference_pool_adapter.*`) for unmodified `Cpp-Thread-Pool`
- [x] Compared Sequential, Reference Cpp-Thread-Pool, BasicCentralizedPool, FIFO, Priority, WorkStealing
- [x] Workloads: CPU-bound, simulated I/O-bound, mixed, small high-frequency, large independent, uneven
- [x] Thread counts: 1, 2, 4, 8, 16
- [x] Python orchestrator (`scripts/run_benchmarks.py`) & Pandas/Matplotlib graph generator (`scripts/analyze_benchmarks.py`)
- [x] Executed actual benchmarks (before + after + Google Benchmark JSON) and generated reports/charts

## Phase 6 — AI Coding Benchmark Module
- [x] 6 real-world tasks with isolated `starter/`, `public_tests/`, `held_out_tests/`, `reference_solution/`
- [x] Automated grading harness (`evaluation/harness/run_eval.py`)
- [x] Validation script (`evaluation/harness/validate_all.py`) — verified **6/6 `[VALID]`**
- [x] Container isolation documentation (`evaluation/README.md`)

## Phase 7 & 8 — Build, DevOps & Documentation
- [x] `CMakeLists.txt` (Release/Debug, sanitizers, options, install rules)
- [x] `examples/` (3 runnable examples verified locally)
- [x] `Dockerfile` & `docker/Dockerfile` (multi-arch AMD64/ARM64)
- [x] `.github/workflows/ci.yml`
- [x] `scripts/build.sh`, `scripts/build.ps1`, `scripts/run_benchmarks.py`, `scripts/analyze_benchmarks.py`
- [x] `.clang-format`, `.clang-tidy`, `LICENSE`, `THIRD_PARTY_NOTICES.md`, `.gitignore`
- [x] `docs/ARCHITECTURE.md`, `docs/OPTIMIZATIONS.md`, `docs/REFERENCE_ANALYSIS.md`, `docs/INTERVIEW_PREP.md`
- [x] Comprehensive `README.md` with Mermaid architecture diagram and verified results
