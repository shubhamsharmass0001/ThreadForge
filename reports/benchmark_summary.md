# ThreadForge Benchmark Analysis

All values below were generated directly from measured runs in `benchmark_results.csv`.

## Best Scheduler per Workload (by Throughput)

| Workload | Best Scheduler | Workers | Tasks | Elapsed (ms) | Throughput (tasks/s) | Speedup vs Seq | P99 (us) |
|----------|----------------|---------|-------|--------------|----------------------|----------------|----------|
| `cpu_bound` | `ThreadForge_WorkStealing` | 8 | 10000 | 3.70 | 2700148.5 | 6.55x | 85.9 |
| `large_independent` | `ThreadForge_FIFO` | 16 | 500 | 1.79 | 279080.2 | 11.39x | 1572.4 |
| `mixed` | `BasicCentralized` | 16 | 2000 | 5.57 | 359021.3 | 14.84x | 5209.8 |
| `simulated_io` | `ThreadForge_WorkStealing` | 16 | 1000 | 9.67 | 103365.6 | 15.54x | 9245.7 |
| `small_high_freq` | `Sequential` | 1 | 50000 | 0.63 | 79038887.1 | 1.00x | 0.1 |
| `uneven` | `ThreadForge_WorkStealing` | 4 | 10000 | 4.20 | 2381009.1 | 3.39x | 1292.7 |

## Charts

- `throughput_scaling.png`
- `cpu_speedup.png`
- `p99_latency_4w.png`
