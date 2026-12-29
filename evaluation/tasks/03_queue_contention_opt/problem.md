# Task 03: Reduce Queue Contention with Sharded Worker Queues

Implement a high-throughput `ShardedTaskPool` in `solution.hpp` replacing the single global mutex queue with per-worker queues and work stealing when a worker's queue is empty.

## Requirements
- Constructor `ShardedTaskPool(std::size_t workers)`.
- `void submit(std::function<void()> fn)` distributes tasks across per-worker queues (e.g., atomic round-robin) so concurrent producers avoid global lock contention.
- Workers pop from their own queue first and steal from another shard when idle.
- `void wait_all()` waits until all submitted tasks finish executing.
- Destructor drains all pending work cleanly.
- Must pass multi-producer / high-frequency stress tests within timeout.
