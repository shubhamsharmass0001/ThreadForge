#!/usr/bin/env python3
"""Validates every AI benchmark task:
  - starter/ MUST fail at least one public or held-out test (intended failure).
  - reference_solution/ MUST pass BOTH public and held-out tests.
"""

import argparse
import json
import sys
from pathlib import Path

from run_eval import detect_cxx, grade_task


def main() -> int:
    parser = argparse.ArgumentParser(description="Validate all ThreadForge AI benchmark tasks")
    parser.add_argument("--output", default=None, help="Write aggregate JSON report")
    parser.add_argument("--cxx", default=None, help="Override C++20 compiler executable")
    args = parser.parse_args()

    repo_eval = Path(__file__).resolve().parent.parent
    tasks_root = repo_eval / "tasks"
    cxx = args.cxx or detect_cxx()

    results = []
    all_valid = True

    for task_dir in sorted(p for p in tasks_root.iterdir() if p.is_dir() and (p / "task.json").exists()):
        starter_report = grade_task(task_dir, task_dir / "starter", cxx)
        ref_report = grade_task(task_dir, task_dir / "reference_solution", cxx)

        starter_failed_as_expected = not starter_report["all_passed"]
        ref_passed_all = ref_report["all_passed"]
        task_valid = starter_failed_as_expected and ref_passed_all
        all_valid = all_valid and task_valid

        status = "VALID" if task_valid else "INVALID"
        print(
            f"[{status}] {task_dir.name}: "
            f"starter_pub={starter_report['public_tests'].get('passed')} "
            f"starter_held={starter_report['held_out_tests'].get('passed')} | "
            f"ref_pub={ref_report['public_tests'].get('passed')} "
            f"ref_held={ref_report['held_out_tests'].get('passed')}"
        )
        results.append(
            {
                "task_id": task_dir.name,
                "valid": task_valid,
                "starter": starter_report,
                "reference": ref_report,
            }
        )

    summary = {"compiler": cxx, "all_valid": all_valid, "tasks": results}
    if args.output:
        out_path = Path(args.output)
        out_path.parent.mkdir(parents=True, exist_ok=True)
        out_path.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")

    return 0 if all_valid else 1


if __name__ == "__main__":
    raise SystemExit(main())
