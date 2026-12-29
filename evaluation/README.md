# ThreadForge AI Coding Benchmark Module

An isolated evaluation suite converting core systems-engineering challenges from
ThreadForge into reproducible coding tasks for AI coding agents.

## Security & Isolation Model

Each task under `evaluation/tasks/<task_id>/` strictly separates:

- `problem.md` — Problem statement and explicit requirements (given to candidate).
- `starter/` — Candidate workspace starting files (given to candidate).
- `public_tests/` — Visible unit tests the candidate may run (given to candidate).
- `held_out_tests/` — **Never mounted or copied into candidate containers.** Used only by the external grader after the candidate finishes.
- `reference_solution/` — **Never mounted or copied into candidate containers.** Used only by `harness/validate_all.py` to prove solvability.

## Task Catalog

| ID | Task | Difficulty | Primary Evaluation Signal |
|----|------|------------|---------------------------|
| `01_work_stealing_deque` | Lock-free Chase-Lev work-stealing deque | Hard | Concurrent steal/pop conservation + grow |
| `02_fix_wait_race_bug` | Fix premature `wait()` & invalid atomic store | Medium | Barrier correctness + clean shutdown |
| `03_queue_contention_opt` | Reduce queue contention via sharded queues | Hard | Correctness + measured throughput ratio |
| `04_task_cancellation` | Queued & cooperative task cancellation | Medium | Cancel skipping + token propagation + metrics |
| `05_priority_aging` | Stable priority queue with aging policy | Medium | Tie-break stability + starvation prevention |
| `06_sbo_memory_opt` | Move-only callable with 48 B SBO | Hard | Move-only semantics + zero `operator new` calls |

## Running the Harness

```bash
# Validate all 6 tasks (starter MUST fail intended tests, reference MUST pass all)
python3 evaluation/harness/validate_all.py

# Grade a candidate workspace directory on a single task
python3 evaluation/harness/run_eval.py \
  --task 01_work_stealing_deque \
  --candidate-dir /path/to/candidate_workspace \
  --output reports/eval_01.json
```
