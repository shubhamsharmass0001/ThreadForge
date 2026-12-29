#!/usr/bin/env python3
"""Analyze ThreadForge benchmark CSV output using Pandas and Matplotlib."""

import argparse
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import pandas as pd


def plot_throughput_by_workers(df: pd.DataFrame, out_dir: Path) -> None:
    workloads = df["workload"].unique()
    cols = 3
    rows = (len(workloads) + cols - 1) // cols
    fig, axes = plt.subplots(rows, cols, figsize=(16, 4.5 * rows), squeeze=False)

    for idx, wl in enumerate(workloads):
        ax = axes[idx // cols][idx % cols]
        sub = df[(df["workload"] == wl) & (df["scheduler"] != "Sequential")]
        for sched, grp in sub.groupby("scheduler"):
            grp = grp.sort_values("workers")
            ax.plot(grp["workers"], grp["throughput_tps"] / 1e3, marker="o", label=sched)
        seq = df[(df["workload"] == wl) & (df["scheduler"] == "Sequential")]
        if not seq.empty:
            ax.axhline(
                seq["throughput_tps"].iloc[0] / 1e3,
                linestyle="--",
                color="gray",
                label="Sequential",
            )
        ax.set_title(wl)
        ax.set_xlabel("Workers")
        ax.set_ylabel("Throughput (K tasks/s)")
        ax.grid(True, alpha=0.3)
        ax.legend(fontsize=7)

    for idx in range(len(workloads), rows * cols):
        axes[idx // cols][idx % cols].axis("off")

    fig.suptitle("ThreadForge Throughput Scaling by Workload", fontsize=14)
    fig.tight_layout()
    fig.savefig(out_dir / "throughput_scaling.png", dpi=150)
    plt.close(fig)


def plot_speedup(df: pd.DataFrame, out_dir: Path) -> None:
    sub = df[(df["scheduler"] != "Sequential") & (df["workload"] == "cpu_bound")]
    if sub.empty:
        return
    fig, ax = plt.subplots(figsize=(9, 5))
    for sched, grp in sub.groupby("scheduler"):
        grp = grp.sort_values("workers")
        ax.plot(grp["workers"], grp["speedup"], marker="s", label=sched)
    ax.set_title("CPU-Bound Speedup vs Sequential Baseline")
    ax.set_xlabel("Worker Threads")
    ax.set_ylabel("Speedup (x)")
    ax.grid(True, alpha=0.3)
    ax.legend()
    fig.tight_layout()
    fig.savefig(out_dir / "cpu_speedup.png", dpi=150)
    plt.close(fig)


def plot_latency_p99(df: pd.DataFrame, out_dir: Path) -> None:
    sub = df[(df["workers"] == 4) & (df["scheduler"] != "Sequential")]
    if sub.empty:
        return
    pivot = sub.pivot(index="workload", columns="scheduler", values="p99_us")
    ax = pivot.plot(kind="bar", figsize=(12, 5.5))
    ax.set_title("P99 Task End-to-End Latency (4 Workers)")
    ax.set_ylabel("P99 Latency (us)")
    ax.set_xlabel("Workload")
    ax.grid(True, axis="y", alpha=0.3)
    plt.xticks(rotation=25, ha="right")
    plt.tight_layout()
    plt.savefig(out_dir / "p99_latency_4w.png", dpi=150)
    plt.close()


def write_summary_markdown(df: pd.DataFrame, out_dir: Path) -> None:
    lines = [
        "# ThreadForge Benchmark Analysis",
        "",
        "All values below were generated directly from measured runs in `benchmark_results.csv`.",
        "",
        "## Best Scheduler per Workload (by Throughput)",
        "",
        "| Workload | Best Scheduler | Workers | Tasks | Elapsed (ms) | Throughput (tasks/s) | Speedup vs Seq | P99 (us) |",
        "|----------|----------------|---------|-------|--------------|----------------------|----------------|----------|",
    ]
    for wl, grp in df.groupby("workload"):
        best = grp.sort_values("throughput_tps", ascending=False).iloc[0]
        lines.append(
            f"| `{wl}` | `{best['scheduler']}` | {int(best['workers'])} | {int(best['tasks'])} "
            f"| {best['elapsed_ms']:.2f} | {best['throughput_tps']:.1f} | {best['speedup']:.2f}x "
            f"| {best['p99_us']:.1f} |"
        )
    lines += [
        "",
        "## Charts",
        "",
        "- `throughput_scaling.png`",
        "- `cpu_speedup.png`",
        "- `p99_latency_4w.png`",
        "",
    ]
    (out_dir / "benchmark_summary.md").write_text("\n".join(lines), encoding="utf-8")


def main() -> int:
    parser = argparse.ArgumentParser(description="Analyze ThreadForge benchmark CSV results")
    parser.add_argument("--csv", default="reports/benchmark_results.csv")
    parser.add_argument("--out-dir", default="reports")
    args = parser.parse_args()

    df = pd.read_csv(args.csv)
    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    plot_throughput_by_workers(df, out_dir)
    plot_speedup(df, out_dir)
    plot_latency_p99(df, out_dir)
    write_summary_markdown(df, out_dir)
    print(f"Generated charts and summary in {out_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
