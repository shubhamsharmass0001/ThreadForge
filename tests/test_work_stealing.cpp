#include <gtest/gtest.h>
#include <threadforge/threadforge.hpp>

#include <atomic>
#include <chrono>
#include <set>
#include <thread>
#include <vector>

using namespace threadforge;

TEST(WorkStealingTest, DequeSingleOwnerAndThievesPreserveAllItems) {
    WorkStealingDeque<int> dq(16);
    constexpr int kItems = 2000;
    std::vector<int> values(kItems);
    for (int i = 0; i < kItems; ++i) {
        values[static_cast<std::size_t>(i)] = i;
    }

    std::atomic<int> popped_or_stolen{0};
    std::atomic<std::uint64_t> checksum{0};
    std::atomic<bool> producer_done{false};

    std::vector<std::jthread> thieves;
    for (int t = 0; t < 4; ++t) {
        thieves.emplace_back([&]() {
            while (!producer_done.load(std::memory_order_acquire) || !dq.empty()) {
                if (int* v = dq.steal()) {
                    checksum.fetch_add(static_cast<std::uint64_t>(*v), std::memory_order_relaxed);
                    popped_or_stolen.fetch_add(1, std::memory_order_relaxed);
                } else {
                    std::this_thread::yield();
                }
            }
        });
    }

    for (int i = 0; i < kItems; ++i) {
        dq.push(&values[static_cast<std::size_t>(i)]);
        if ((i & 3) == 0) {
            if (int* v = dq.pop()) {
                checksum.fetch_add(static_cast<std::uint64_t>(*v), std::memory_order_relaxed);
                popped_or_stolen.fetch_add(1, std::memory_order_relaxed);
            }
        }
    }
    producer_done.store(true, std::memory_order_release);

    while (int* v = dq.pop()) {
        checksum.fetch_add(static_cast<std::uint64_t>(*v), std::memory_order_relaxed);
        popped_or_stolen.fetch_add(1, std::memory_order_relaxed);
    }

    for (auto& th : thieves) {
        th.join();
    }

    const std::uint64_t expected = static_cast<std::uint64_t>(kItems) * (kItems - 1) / 2;
    EXPECT_EQ(popped_or_stolen.load(), kItems);
    EXPECT_EQ(checksum.load(), expected);
}

TEST(WorkStealingTest, NestedRecursiveSubmissionsAndStealing) {
    PoolConfig cfg;
    cfg.policy = SchedulingPolicy::WorkStealing;
    cfg.min_workers = 4;
    cfg.max_workers = 4;
    ThreadPool pool(cfg);

    std::atomic<int> leaves{0};
    auto spawn = [&](auto&& self, int depth) -> void {
        if (depth == 0) {
            leaves.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        pool.enqueue([&self, depth]() { self(self, depth - 1); });
        pool.enqueue([&self, depth]() { self(self, depth - 1); });
    };

    pool.enqueue([&]() { spawn(spawn, 10); }); // 2^10 = 1024 leaves
    pool.wait_all();

    EXPECT_EQ(leaves.load(), 1024);
    const auto m = pool.metrics();
    EXPECT_EQ(m.completed_tasks, 2047u); // 2^11 - 1 nodes
    EXPECT_GT(m.steal_attempts, 0u);
}

TEST(WorkStealingTest, UnevenLoadDistributesAcrossWorkers) {
    PoolConfig cfg;
    cfg.policy = SchedulingPolicy::WorkStealing;
    cfg.min_workers = 4;
    cfg.max_workers = 4;
    ThreadPool pool(cfg);

    std::atomic<int> done{0};
    pool.enqueue([&]() {
        for (int i = 0; i < 200; ++i) {
            pool.enqueue([&]() {
                volatile std::uint64_t s = 0;
                for (int k = 0; k < 2000; ++k) {
                    s += static_cast<std::uint64_t>(k);
                }
                (void)s;
                done.fetch_add(1, std::memory_order_relaxed);
            });
        }
    });

    pool.wait_all();
    EXPECT_EQ(done.load(), 200);
    EXPECT_GT(pool.metrics().steal_successes, 0u);
}

TEST(WorkStealingTest, RecursiveForkJoinAwaitPreventsDeadlock) {
    PoolConfig cfg;
    cfg.policy = SchedulingPolicy::WorkStealing;
    cfg.min_workers = 4;
    cfg.max_workers = 4;
    ThreadPool pool(cfg);

    auto fib = [&](auto&& self, int n) -> int {
        if (n <= 15) {
            int a = 0;
            int b = 1;
            for (int i = 0; i < n; ++i) {
                int next = a + b;
                a = b;
                b = next;
            }
            return a;
        }
        auto left = pool.submit([&self, n]() { return self(self, n - 1); });
        int right = self(self, n - 2);
        return pool.await(left) + right;
    };

    EXPECT_EQ(fib(fib, 24), 46368);
    pool.wait_all();
}
