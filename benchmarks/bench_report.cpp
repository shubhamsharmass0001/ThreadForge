#include "basic_centralized_pool.hpp"

#include <threadforge/threadforge.hpp>

#ifdef THREADFORGE_HAS_REFERENCE_POOL
#include "reference_pool_adapter.hpp"
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#include <psapi.h>
#elif defined(__linux__) || defined(__APPLE__)
#include <sys/resource.h>
#endif

namespace {

using Clock = std::chrono::steady_clock;

std::uint64_t get_peak_rss_kb() {
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        return static_cast<std::uint64_t>(pmc.PeakWorkingSetSize / 1024);
    }
    return 0;
#elif defined(__linux__)
    struct rusage ru{};
    if (getrusage(RUSAGE_SELF, &ru) == 0) {
        return static_cast<std::uint64_t>(ru.ru_maxrss);
    }
    return 0;
#elif defined(__APPLE__)
    struct rusage ru{};
    if (getrusage(RUSAGE_SELF, &ru) == 0) {
        return static_cast<std::uint64_t>(ru.ru_maxrss / 1024);
    }
    return 0;
#else
    return 0;
#endif
}

inline void cpu_burn(std::uint64_t iters) {
    volatile std::uint64_t x = 1469598103934665603ULL;
    for (std::uint64_t i = 0; i < iters; ++i) {
        x = (x ^ i) * 1099511628211ULL;
    }
    (void)x;
}

inline void simulated_io(std::uint64_t micros) {
    const auto end = Clock::now() + std::chrono::microseconds(micros);
    while (Clock::now() < end) {
        std::this_thread::yield();
    }
}

enum class Workload {
    CpuBound,
    SimulatedIo,
    Mixed,
    SmallHighFreq,
    LargeIndependent,
    Uneven,
};

const char* workload_name(Workload w) {
    switch (w) {
    case Workload::CpuBound:
        return "cpu_bound";
    case Workload::SimulatedIo:
        return "simulated_io";
    case Workload::Mixed:
        return "mixed";
    case Workload::SmallHighFreq:
        return "small_high_freq";
    case Workload::LargeIndependent:
        return "large_independent";
    case Workload::Uneven:
        return "uneven";
    }
    return "unknown";
}

void run_unit_work(Workload w, std::size_t idx) {
    switch (w) {
    case Workload::CpuBound:
        cpu_burn(2500);
        break;
    case Workload::SimulatedIo:
        simulated_io(150);
        break;
    case Workload::Mixed:
        if ((idx & 1) == 0) {
            cpu_burn(2000);
        } else {
            simulated_io(80);
        }
        break;
    case Workload::SmallHighFreq:
        cpu_burn(20);
        break;
    case Workload::LargeIndependent:
        cpu_burn(40000);
        break;
    case Workload::Uneven:
        cpu_burn((idx % 20 == 0) ? 25000 : 200);
        break;
    }
}

struct ResultRow {
    std::string workload;
    std::string scheduler;
    std::size_t workers = 0;
    std::size_t tasks = 0;
    double elapsed_ms = 0.0;
    double throughput_tps = 0.0;
    double p50_us = 0.0;
    double p95_us = 0.0;
    double p99_us = 0.0;
    double speedup = 1.0;
    std::uint64_t peak_rss_kb = 0;
};

double percentile(std::vector<double>& v, double p) {
    if (v.empty()) {
        return 0.0;
    }
    std::sort(v.begin(), v.end());
    const double idx = p * static_cast<double>(v.size() - 1);
    const auto lo = static_cast<std::size_t>(std::floor(idx));
    const auto hi = static_cast<std::size_t>(std::ceil(idx));
    if (lo == hi) {
        return v[lo];
    }
    const double frac = idx - static_cast<double>(lo);
    return v[lo] * (1.0 - frac) + v[hi] * frac;
}

template <typename Fn>
ResultRow measure_run(Workload w, const std::string& scheduler, std::size_t workers,
                      std::size_t tasks, int repeats, Fn&& fn) {
    // Warmup
    {
        std::vector<double> dummy;
        (void)fn(std::min<std::size_t>(tasks, 256), dummy);
    }

    std::vector<double> times_ms;
    std::vector<double> all_lats_us;
    times_ms.reserve(static_cast<std::size_t>(repeats));

    for (int r = 0; r < repeats; ++r) {
        std::vector<double> lats_us;
        const double ms = fn(tasks, lats_us);
        times_ms.push_back(ms);
        if (all_lats_us.empty()) {
            all_lats_us = std::move(lats_us);
        }
    }

    std::sort(times_ms.begin(), times_ms.end());
    const double median_ms = times_ms[times_ms.size() / 2];

    ResultRow row;
    row.workload = workload_name(w);
    row.scheduler = scheduler;
    row.workers = workers;
    row.tasks = tasks;
    row.elapsed_ms = median_ms;
    row.throughput_tps = median_ms > 0.0 ? (static_cast<double>(tasks) / (median_ms / 1000.0)) : 0.0;
    row.p50_us = percentile(all_lats_us, 0.50);
    row.p95_us = percentile(all_lats_us, 0.95);
    row.p99_us = percentile(all_lats_us, 0.99);
    row.peak_rss_kb = get_peak_rss_kb();
    return row;
}

double run_sequential(Workload w, std::size_t tasks, std::vector<double>& lats_us) {
    const std::size_t sample_stride = std::max<std::size_t>(1, tasks / 1024);
    lats_us.reserve(tasks / sample_stride + 1);
    const auto t0 = Clock::now();
    for (std::size_t i = 0; i < tasks; ++i) {
        const auto s0 = (i % sample_stride == 0) ? Clock::now() : Clock::time_point{};
        run_unit_work(w, i);
        if (i % sample_stride == 0) {
            lats_us.push_back(
                std::chrono::duration<double, std::micro>(Clock::now() - s0).count());
        }
    }
    return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}

double run_basic_pool(Workload w, std::size_t workers, std::size_t tasks,
                      std::vector<double>& lats_us) {
    const std::size_t sample_stride = std::max<std::size_t>(1, tasks / 1024);
    const std::size_t n_samples = (tasks + sample_stride - 1) / sample_stride;
    lats_us.assign(n_samples, 0.0);

    threadforge::bench::BasicCentralizedPool pool(workers);
    const auto t0 = Clock::now();
    for (std::size_t i = 0; i < tasks; ++i) {
        const bool sample = (i % sample_stride == 0);
        const std::size_t si = i / sample_stride;
        const auto submit_t = sample ? Clock::now() : Clock::time_point{};
        pool.enqueue([w, i, sample, si, submit_t, &lats_us]() {
            run_unit_work(w, i);
            if (sample) {
                lats_us[si] =
                    std::chrono::duration<double, std::micro>(Clock::now() - submit_t).count();
            }
        });
    }
    pool.wait_all();
    return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}

double run_threadforge(Workload w, threadforge::SchedulingPolicy policy, std::size_t workers,
                       std::size_t tasks, std::vector<double>& lats_us) {
    const std::size_t sample_stride = std::max<std::size_t>(1, tasks / 1024);
    const std::size_t n_samples = (tasks + sample_stride - 1) / sample_stride;
    lats_us.assign(n_samples, 0.0);

    threadforge::PoolConfig cfg;
    cfg.policy = policy;
    cfg.min_workers = workers;
    cfg.max_workers = workers;
    cfg.enable_latency_tracking = false;
    threadforge::ThreadPool pool(cfg);

    const auto t0 = Clock::now();
    for (std::size_t i = 0; i < tasks; ++i) {
        const bool sample = (i % sample_stride == 0);
        const std::size_t si = i / sample_stride;
        const auto submit_t = sample ? Clock::now() : Clock::time_point{};
        if (policy == threadforge::SchedulingPolicy::Priority) {
            pool.enqueue_with_options(
                threadforge::TaskOptions::with_priority(static_cast<threadforge::Priority>(i & 7)),
                [w, i, sample, si, submit_t, &lats_us]() {
                    run_unit_work(w, i);
                    if (sample) {
                        lats_us[si] =
                            std::chrono::duration<double, std::micro>(Clock::now() - submit_t)
                                .count();
                    }
                });
        } else {
            pool.enqueue([w, i, sample, si, submit_t, &lats_us]() {
                run_unit_work(w, i);
                if (sample) {
                    lats_us[si] =
                        std::chrono::duration<double, std::micro>(Clock::now() - submit_t).count();
                }
            });
        }
    }
    pool.wait_all();
    return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}

#ifdef THREADFORGE_HAS_REFERENCE_POOL
double run_reference_pool(Workload w, std::size_t workers, std::size_t tasks,
                          std::vector<double>& lats_us) {
    const std::size_t sample_stride = std::max<std::size_t>(1, tasks / 1024);
    const std::size_t n_samples = (tasks + sample_stride - 1) / sample_stride;
    lats_us.assign(n_samples, 0.0);

    threadforge::bench::ReferencePoolAdapter pool(workers);
    std::vector<std::future<void>> futs;
    futs.reserve(tasks);
    const auto t0 = Clock::now();
    for (std::size_t i = 0; i < tasks; ++i) {
        const bool sample = (i % sample_stride == 0);
        const std::size_t si = i / sample_stride;
        const auto submit_t = sample ? Clock::now() : Clock::time_point{};
        futs.push_back(pool.push([w, i, sample, si, submit_t, &lats_us]() {
            run_unit_work(w, i);
            if (sample) {
                lats_us[si] =
                    std::chrono::duration<double, std::micro>(Clock::now() - submit_t).count();
            }
        }));
    }
    // Call fut.get() explicitly because the reference repo's pool.wait() returns prematurely.
    for (auto& f : futs) {
        f.get();
    }
    return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}
#endif

void write_csv(const std::string& path, const std::vector<ResultRow>& rows) {
    std::ofstream out(path);
    out << "workload,scheduler,workers,tasks,elapsed_ms,throughput_tps,p50_us,p95_us,p99_us,speedup,peak_rss_kb\n";
    out << std::fixed << std::setprecision(3);
    for (const auto& r : rows) {
        out << r.workload << ',' << r.scheduler << ',' << r.workers << ',' << r.tasks << ','
            << r.elapsed_ms << ',' << r.throughput_tps << ',' << r.p50_us << ',' << r.p95_us << ','
            << r.p99_us << ',' << r.speedup << ',' << r.peak_rss_kb << '\n';
    }
}

void write_json(const std::string& path, const std::vector<ResultRow>& rows, int repeats) {
    std::ofstream out(path);
    out << std::fixed << std::setprecision(3);
    out << "{\n"
        << "  \"hardware_concurrency\": " << std::thread::hardware_concurrency() << ",\n"
        << "  \"repeats\": " << repeats << ",\n"
        << "  \"results\": [\n";
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const auto& r = rows[i];
        out << "    {\"workload\": \"" << r.workload << "\", \"scheduler\": \"" << r.scheduler
            << "\", \"workers\": " << r.workers << ", \"tasks\": " << r.tasks
            << ", \"elapsed_ms\": " << r.elapsed_ms
            << ", \"throughput_tps\": " << r.throughput_tps
            << ", \"p50_us\": " << r.p50_us << ", \"p95_us\": " << r.p95_us
            << ", \"p99_us\": " << r.p99_us << ", \"speedup\": " << r.speedup
            << ", \"peak_rss_kb\": " << r.peak_rss_kb << "}"
            << (i + 1 < rows.size() ? "," : "") << "\n";
    }
    out << "  ]\n}\n";
}

} // namespace

int main(int argc, char** argv) {
    std::string out_dir = "reports";
    int repeats = 3;
    bool quick = false;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--out-dir" && i + 1 < argc) {
            out_dir = argv[++i];
        } else if (arg == "--repeats" && i + 1 < argc) {
            repeats = std::max(1, std::stoi(argv[++i]));
        } else if (arg == "--quick") {
            quick = true;
        }
    }

    const std::vector<std::pair<Workload, std::size_t>> workloads =
        quick
            ? std::vector<std::pair<Workload, std::size_t>>{
                  {Workload::CpuBound, 10000},
                  {Workload::SmallHighFreq, 50000},
                  {Workload::Uneven, 10000},
                  {Workload::SimulatedIo, 1000},
                  {Workload::Mixed, 2000},
                  {Workload::LargeIndependent, 500},
              }
            : std::vector<std::pair<Workload, std::size_t>>{
                  {Workload::CpuBound, 50000},
                  {Workload::SmallHighFreq, 200000},
                  {Workload::Uneven, 20000},
                  {Workload::SimulatedIo, 2000},
                  {Workload::Mixed, 5000},
                  {Workload::LargeIndependent, 1000},
              };

    const std::vector<std::size_t> thread_counts = {1, 2, 4, 8, 16};
    std::vector<ResultRow> rows;

    std::cout << "Running ThreadForge benchmark suite (repeats=" << repeats
              << ", hw_threads=" << std::thread::hardware_concurrency() << ")...\n";

    for (const auto& [w, tasks] : workloads) {
        auto seq = measure_run(w, "Sequential", 1, tasks, repeats,
                               [w](std::size_t n, std::vector<double>& l) {
                                   return run_sequential(w, n, l);
                               });
        const double baseline_ms = seq.elapsed_ms;
        rows.push_back(seq);
        std::cout << "  [" << seq.workload << "] Sequential: " << std::fixed << std::setprecision(2)
                  << seq.elapsed_ms << " ms (" << seq.throughput_tps << " tasks/s)\n";

        for (std::size_t tc : thread_counts) {
            auto push_row = [&](ResultRow r) {
                r.speedup = r.elapsed_ms > 0.0 ? baseline_ms / r.elapsed_ms : 0.0;
                std::cout << "  [" << r.workload << "] " << r.scheduler << " (w=" << tc
                          << "): " << std::fixed << std::setprecision(2) << r.elapsed_ms
                          << " ms | speedup=" << r.speedup << "x | p99=" << r.p99_us << " us\n";
                rows.push_back(std::move(r));
            };

            push_row(measure_run(w, "BasicCentralized", tc, tasks, repeats,
                                 [w, tc](std::size_t n, std::vector<double>& l) {
                                     return run_basic_pool(w, tc, n, l);
                                 }));
            push_row(measure_run(w, "ThreadForge_FIFO", tc, tasks, repeats,
                                 [w, tc](std::size_t n, std::vector<double>& l) {
                                     return run_threadforge(w, threadforge::SchedulingPolicy::Fifo,
                                                            tc, n, l);
                                 }));
            push_row(measure_run(w, "ThreadForge_Priority", tc, tasks, repeats,
                                 [w, tc](std::size_t n, std::vector<double>& l) {
                                     return run_threadforge(
                                         w, threadforge::SchedulingPolicy::Priority, tc, n, l);
                                 }));
            push_row(measure_run(w, "ThreadForge_WorkStealing", tc, tasks, repeats,
                                 [w, tc](std::size_t n, std::vector<double>& l) {
                                     return run_threadforge(
                                         w, threadforge::SchedulingPolicy::WorkStealing, tc, n, l);
                                 }));
#ifdef THREADFORGE_HAS_REFERENCE_POOL
            push_row(measure_run(w, "Reference_CppThreadPool", tc, tasks, repeats,
                                 [w, tc](std::size_t n, std::vector<double>& l) {
                                     return run_reference_pool(w, tc, n, l);
                                 }));
#endif
        }
    }

    const std::string csv_path = out_dir + "/benchmark_results.csv";
    const std::string json_path = out_dir + "/benchmark_results.json";
    write_csv(csv_path, rows);
    write_json(json_path, rows, repeats);
    std::cout << "Wrote " << csv_path << " and " << json_path << "\n";
    return 0;
}
