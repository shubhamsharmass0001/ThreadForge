#!/usr/bin/env python3
"""Automated grading harness for ThreadForge AI coding benchmark tasks.

Compiles a candidate directory separately against public_tests and held_out_tests
inside a temporary build directory (never modifying the candidate workspace or
exposing held_out_tests/reference_solution to candidate code).
"""

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path


def detect_cxx() -> str:
    for env_key in ("CXX",):
        if os.environ.get(env_key):
            return os.environ[env_key]
    for candidate in ("g++", "clang++"):
        if shutil.which(candidate):
            return candidate
    raise RuntimeError("No C++20 compiler (g++ or clang++) found on PATH")


def compile_and_run(
    cxx: str,
    candidate_dir: Path,
    test_file: Path,
    timeout_s: int,
    extra_flags: list[str],
    work_dir: Path,
) -> dict:
    exe_name = test_file.stem + (".exe" if os.name == "nt" else "")
    exe_path = work_dir / exe_name

    compile_cmd = [
        cxx,
        "-std=c++20",
        "-O2",
        "-Wall",
        "-Wextra",
        "-pthread",
        f"-I{candidate_dir}",
        str(test_file),
        *extra_flags,
        "-o",
        str(exe_path),
    ]

    t0 = time.monotonic()
    comp = subprocess.run(
        compile_cmd,
        capture_output=True,
        text=True,
        timeout=timeout_s,
    )
    compile_s = time.monotonic() - t0
    if comp.returncode != 0:
        return {
            "compiled": False,
            "passed": False,
            "compile_seconds": round(compile_s, 3),
            "run_seconds": 0.0,
            "exit_code": comp.returncode,
            "stdout": comp.stdout[-2000:],
            "stderr": comp.stderr[-2000:],
        }

    t1 = time.monotonic()
    try:
        run = subprocess.run(
            [str(exe_path)],
            capture_output=True,
            text=True,
            timeout=timeout_s,
        )
        run_s = time.monotonic() - t1
        return {
            "compiled": True,
            "passed": run.returncode == 0,
            "compile_seconds": round(compile_s, 3),
            "run_seconds": round(run_s, 3),
            "exit_code": run.returncode,
            "stdout": run.stdout[-2000:],
            "stderr": run.stderr[-2000:],
        }
    except subprocess.TimeoutExpired:
        return {
            "compiled": True,
            "passed": False,
            "timed_out": True,
            "compile_seconds": round(compile_s, 3),
            "run_seconds": float(timeout_s),
            "exit_code": -1,
            "stdout": "",
            "stderr": f"Execution exceeded timeout of {timeout_s}s",
        }


def grade_task(task_dir: Path, candidate_dir: Path, cxx: str) -> dict:
    meta = json.loads((task_dir / "task.json").read_text(encoding="utf-8"))
    timeout_s = int(meta.get("timeout_seconds", 20))
    extra_flags = list(meta.get("extra_cxx_flags", []))

    report = {
        "task_id": meta["id"],
        "title": meta["title"],
        "difficulty": meta["difficulty"],
        "candidate_dir": str(candidate_dir),
        "compiler": cxx,
        "public_tests": {},
        "held_out_tests": {},
        "all_passed": False,
    }

    with tempfile.TemporaryDirectory(prefix="tf_eval_") as tmp:
        work_dir = Path(tmp)
        pub_file = task_dir / "public_tests" / "test_public.cpp"
        held_file = task_dir / "held_out_tests" / "test_held_out.cpp"

        report["public_tests"] = compile_and_run(
            cxx, candidate_dir, pub_file, timeout_s, extra_flags, work_dir
        )
        report["held_out_tests"] = compile_and_run(
            cxx, candidate_dir, held_file, timeout_s, extra_flags, work_dir
        )

    report["all_passed"] = (
        report["public_tests"].get("passed", False)
        and report["held_out_tests"].get("passed", False)
    )
    return report


def main() -> int:
    parser = argparse.ArgumentParser(description="Grade a ThreadForge AI benchmark task submission")
    parser.add_argument("--task", required=True, help="Task ID under evaluation/tasks/")
    parser.add_argument("--candidate-dir", required=True, help="Path to candidate solution directory")
    parser.add_argument("--tasks-root", default=None, help="Override tasks root directory")
    parser.add_argument("--output", default=None, help="Write JSON report to this path")
    parser.add_argument("--cxx", default=None, help="Override C++20 compiler executable")
    args = parser.parse_args()

    repo_eval = Path(__file__).resolve().parent.parent
    tasks_root = Path(args.tasks_root) if args.tasks_root else (repo_eval / "tasks")
    task_dir = tasks_root / args.task
    if not task_dir.is_dir():
        print(f"Task directory not found: {task_dir}", file=sys.stderr)
        return 2

    cxx = args.cxx or detect_cxx()
    report = grade_task(task_dir, Path(args.candidate_dir).resolve(), cxx)
    payload = json.dumps(report, indent=2)
    print(payload)

    if args.output:
        out_path = Path(args.output)
        out_path.parent.mkdir(parents=True, exist_ok=True)
        out_path.write_text(payload + "\n", encoding="utf-8")

    return 0 if report["all_passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
