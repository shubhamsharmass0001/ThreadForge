#include "basic_centralized_pool.hpp"

#include <benchmark/benchmark.h>
#include <threadforge/threadforge.hpp>

#ifdef THREADFORGE_HAS_REFERENCE_POOL
#include "reference_pool_adapter.hpp"
#endif

#include <atomic>
#include <cstdint>
#include <vector>

namespace {

inline void cpu_work(std::uint64_t iters) {
    volatile std::uint64_t acc = 0;
    for (std::uint64_t i = 0; i < iters; ++i) {
        acc = (acc * 6364136223846793005ULL + 1442695040888963407ULL) ^ i;
    }
    benchmark::DoNotOptimize(acc);
}

void BM_Sequential_CPU(benchmark::State& state) {
    const auto tasks = static_cast<std::size_t>(state.range(0));
    constexpr std::uint64_t kIters = 2000;
    for (auto _ : state) {
        std::uint64_t done = 0;
        for (std::size_t i = 0; i < tasks; ++i) {
            cpu_work(kIters);
            ++done;
        }
        benchmark::DoNotOptimize(done);
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) *
                            static_cast<int64_t>(tasks));
}

void BM_BasicCentralized_CPU(benchmark::State& state) {
    const auto workers = static_cast<std::size_t>(state.range(0));
    const auto tasks = static_cast<std::size_t>(state.range(1));
    constexpr std::uint64_t kIters = 2000;
    threadforge::bench::BasicCentralizedPool pool(workers);
    for (auto _ : state) {
        std::atomic<std::size_t> done{0};
        for (std::size_t i = 0; i < tasks; ++i) {
            pool.enqueue([&]() {
                cpu_work(kIters);
                done.fetch_add(1, std::memory_order_relaxed);
            });
        }
        pool.wait_all();
        benchmark::DoNotOptimize(done.load());
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) *
                            static_cast<int64_t>(tasks));
}

template <threadforge::SchedulingPolicy Policy>
void BM_ThreadForge_CPU(benchmark::State& state) {
    const auto workers = static_cast<std::size_t>(state.range(0));
    const auto tasks = static_cast<std::size_t>(state.range(1));
    constexpr std::uint64_t kIters = 2000;
    threadforge::PoolConfig cfg;
    cfg.policy = Policy;
    cfg.min_workers = workers;
    cfg.max_workers = workers;
    cfg.enable_latency_tracking = false;
    threadforge::ThreadPool pool(cfg);
    for (auto _ : state) {
        std::atomic<std::size_t> done{0};
        for (std::size_t i = 0; i < tasks; ++i) {
            pool.enqueue_with_options(
                threadforge::TaskOptions::with_priority(static_cast<threadforge::Priority>(i & 7)),
                [&]() {
                    cpu_work(kIters);
                    done.fetch_add(1, std::memory_order_relaxed);
                });
        }
        pool.wait_all();
        benchmark::DoNotOptimize(done.load());
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) *
                            static_cast<int64_t>(tasks));
}

#ifdef THREADFORGE_HAS_REFERENCE_POOL
void BM_ReferencePool_CPU(benchmark::State& state) {
    const auto workers = static_cast<std::size_t>(state.range(0));
    const auto tasks = static_cast<std::size_t>(state.range(1));
    constexpr std::uint64_t kIters = 2000;
    threadforge::bench::ReferencePoolAdapter pool(workers);
    for (auto _ : state) {
        std::vector<std::future<void>> futs;
        futs.reserve(tasks);
        for (std::size_t i = 0; i < tasks; ++i) {
            futs.push_back(pool.push([&]() { cpu_work(kIters); }));
        }
        for (auto& f : futs) {
            f.get();
        }
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) *
                            static_cast<int64_t>(tasks));
}
#endif

} // namespace

BENCHMARK(BM_Sequential_CPU)->Arg(10000);
BENCHMARK(BM_BasicCentralized_CPU)->Args({1, 10000})->Args({2, 10000})->Args({4, 10000})->Args({8, 10000});
BENCHMARK_TEMPLATE(BM_ThreadForge_CPU, threadforge::SchedulingPolicy::Fifo)
    ->Args({1, 10000})->Args({2, 10000})->Args({4, 10000})->Args({8, 10000});
BENCHMARK_TEMPLATE(BM_ThreadForge_CPU, threadforge::SchedulingPolicy::Priority)
    ->Args({1, 10000})->Args({2, 10000})->Args({4, 10000})->Args({8, 10000});
BENCHMARK_TEMPLATE(BM_ThreadForge_CPU, threadforge::SchedulingPolicy::WorkStealing)
    ->Args({1, 10000})->Args({2, 10000})->Args({4, 10000})->Args({8, 10000});
#ifdef THREADFORGE_HAS_REFERENCE_POOL
BENCHMARK(BM_ReferencePool_CPU)->Args({1, 10000})->Args({2, 10000})->Args({4, 10000})->Args({8, 10000});
#endif

BENCHMARK_MAIN();
