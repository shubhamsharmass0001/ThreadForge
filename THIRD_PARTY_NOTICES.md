# Third-Party Notices

## Reference Design Attribution

ThreadForge was designed as an independent C++20 implementation inspired by the
core problem scope and scheduling concepts (FIFO, LIFO, and prioritized task
pools with future-based notifications) of:

- **Cpp-Thread-Pool** by Andrea Casalino
- Repository: https://github.com/andreacasalino/Cpp-Thread-Pool
- Commit analyzed: `6dfe65a` (`Merge pull request #4 from andreacasalino/Refactoring`)

**License status of reference repository:** At the time of analysis
(`6dfe65a`), no `LICENSE` file was present in the reference repository.
Accordingly, **no source code was copied or adapted** from `Cpp-Thread-Pool`
into ThreadForge. ThreadForge is written from scratch under the MIT License.
Benchmarking against the reference repository uses an external opt-in CMake
path (`-DTHREADFORGE_REFERENCE_REPO=/path/to/Cpp-Thread-Pool`) so the reference
header is never vendored into this repository.

## External Dependencies (fetched via CMake `FetchContent` when enabled)

- **GoogleTest** (BSD-3-Clause) — https://github.com/google/googletest
- **Google Benchmark** (Apache-2.0) — https://github.com/google/benchmark
