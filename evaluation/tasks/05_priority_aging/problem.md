# Task 05: Implement Stable Priority Queue with Aging Policy

Implement `AgingPriorityQueue<T>` in `solution.hpp`.

## Requirements
1. Higher effective priority pops first.
2. Equal effective priorities pop in **strict FIFO insertion order** (monotonic sequence tie-breaker).
3. Effective priority increases by `boost_per_interval` for every `aging_interval` elapsed since `enqueue_time`, capped at `max_boost`.
4. `push(T value, std::int32_t priority, TimePoint enqueue_time)`
5. `T pop(TimePoint now)` — selects the highest effective priority item at timestamp `now`.
6. `bool empty() const noexcept` and `std::size_t size() const noexcept`.
