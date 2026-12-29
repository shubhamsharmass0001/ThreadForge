#include <threadforge/threadforge.hpp>

#include <iostream>

int parallel_fib(threadforge::ThreadPool& pool, int n) {
    if (n <= 18) {
        int a = 0;
        int b = 1;
        for (int i = 0; i < n; ++i) {
            int next = a + b;
            a = b;
            b = next;
        }
        return a;
    }
    auto left = pool.submit(parallel_fib, std::ref(pool), n - 1);
    auto right = parallel_fib(pool, n - 2);
    return pool.await(left) + right;
}

int main() {
    threadforge::PoolConfig cfg;
    cfg.policy = threadforge::SchedulingPolicy::WorkStealing;
    cfg.min_workers = 4;
    cfg.max_workers = 4;
    threadforge::ThreadPool pool(cfg);

    const int result = parallel_fib(pool, 30);
    pool.wait_all();
    const auto m = pool.metrics();

    std::cout << "fib(30) = " << result << "\n";
    std::cout << "Submitted: " << m.total_submitted << ", Completed: " << m.completed_tasks
              << ", Steal attempts: " << m.steal_attempts
              << ", Steal successes: " << m.steal_successes << "\n";
    return 0;
}
