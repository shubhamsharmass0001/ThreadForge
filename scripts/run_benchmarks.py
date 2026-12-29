#!/usr/bin/env python3
"""Automated benchmark runner for ThreadForge.

Executes the compiled CSV/JSON benchmark harness (and optionally Google
Benchmark), saving timestamped and canonical reports under reports/.
"""

import argparse
import os
import platform
import subprocess
import sys
import time
from pathlib import Path


def find_executable(build_dir: Path, name: str) -> Path:
    candidates = [
        build_dir / "benchmarks" / name,
        build_dir / "benchmarks" / f"{name}.exe",
        build_dir / "benchmarks" / "Release" / f"{name}.exe",
        build_dir / name,
        build_dir / f"{name}.exe",
    ]
    for path in candidates:
        if path.exists():
            return path
    raise FileNotFoundError(f"Could not find benchmark executable '{name}' under {build_dir}")


def main() -> int:
    parser = argparse.ArgumentParser(description="Run ThreadForge performance benchmarks")
    parser.add_argument("--build-dir", default="build", help="CMake build directory")
    parser.add_argument("--out-dir", default="reports", help="Output directory for CSV/JSON reports")
    parser.add_argument("--repeats", type=int, default=3, help="Repeated runs per configuration")
    parser.add_argument("--quick", action="store_true", help="Use smaller task counts for fast runs")
    parser.add_argument("--gbench", action="store_true", help="Also execute Google Benchmark JSON output")
    args = parser.parse_args()

    build_dir = Path(args.build_dir).resolve()
    out_dir = Path(args.out_dir).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    exe = find_executable(build_dir, "threadforge_bench_report")
    cmd = [str(exe), "--out-dir", str(out_dir), "--repeats", str(args.repeats)]
    if args.quick:
        cmd.append("--quick")

    print(f"Host: {platform.platform()} | CPU count: {os.cpu_count()}")
    print(f"Running: {' '.join(cmd)}")
    start = time.monotonic()
    res = subprocess.run(cmd, check=False)
    elapsed = time.monotonic() - start
    if res.returncode != 0:
        print(f"Benchmark runner failed with exit code {res.returncode}", file=sys.stderr)
        return res.returncode
    print(f"Completed in {elapsed:.1f}s")

    if args.gbench:
        gbench_exe = find_executable(build_dir, "threadforge_gbench")
        gbench_out = out_dir / "gbench_results.json"
        gcmd = [
            str(gbench_exe),
            "--benchmark_format=json",
            f"--benchmark_out={gbench_out}",
            "--benchmark_repetitions=3",
        ]
        print(f"Running: {' '.join(gcmd)}")
        gres = subprocess.run(gcmd, check=False)
        if gres.returncode != 0:
            return gres.returncode

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
