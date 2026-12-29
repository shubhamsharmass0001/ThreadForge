#include <gtest/gtest.h>
#include <threadforge/threadforge.hpp>

#include <array>
#include <atomic>
#include <latch>
#include <memory>
#include <stdexcept>
#include <vector>

using namespace threadforge;

TEST(CoreSchedulingTest, InvalidWorkerCountsThrow) {
    EXPECT_THROW(ThreadPool(0), std::invalid_argument);

    PoolConfig bad;
    bad.min_workers = 4;
    bad.max_workers = 2;
    EXPECT_THROW(ThreadPool{bad}, std::invalid_argument);
}

TEST(CoreSchedulingTest, EmptyPoolWaitAllAndShutdown) {
    ThreadPool pool(4);
    pool.wait_all();
    EXPECT_EQ(pool.in_flight_count(), 0u);
    EXPECT_EQ(pool.queue_depth(), 0u);
    pool.shutdown();
    pool.shutdown(); // idempotent
    EXPECT_TRUE(pool.is_stopped());
}

TEST(CoreSchedulingTest, SingleAndMultipleWorkerExecution) {
    for (std::size_t workers : {1u, 2u, 4u, 8u}) {
        ThreadPool pool(workers);
        EXPECT_EQ(pool.worker_count(), workers);

        std::atomic<int> sum{0};
        TaskGroup<int> group(pool);
        for (int i = 1; i <= 100; ++i) {
            group.add([i, &sum]() {
                sum.fetch_add(i, std::memory_order_relaxed);
                return i * 2;
            });
        }
        auto results = group.get_all();
        pool.wait_all();
        EXPECT_EQ(sum.load(), 5050);
        ASSERT_EQ(results.size(), 100u);
        EXPECT_EQ(results.front(), 2);
        EXPECT_EQ(results.back(), 200);
    }
}

TEST(CoreSchedulingTest, FifoOrderingOnSingleWorker) {
    ThreadPool pool(1, SchedulingPolicy::Fifo);
    std::latch started(1);
    std::latch release(1);
    std::vector<int> order;

    auto blocker = pool.submit([&]() {
        started.count_down();
        release.wait();
    });
    started.wait();
    for (int i = 0; i < 10; ++i) {
        (void)pool.submit([i, &order]() { order.push_back(i); });
    }
    release.count_down();
    blocker.wait();
    pool.wait_all();

    ASSERT_EQ(order.size(), 10u);
    for (int i = 0; i < 10; ++i) {
        EXPECT_EQ(order[static_cast<std::size_t>(i)], i);
    }
}

TEST(CoreSchedulingTest, LifoOrderingOnSingleWorker) {
    ThreadPool pool(1, SchedulingPolicy::Lifo);
    std::latch started(1);
    std::latch release(1);
    std::vector<int> order;

    auto blocker = pool.submit([&]() {
        started.count_down();
        release.wait();
    });
    started.wait();
    for (int i = 0; i < 10; ++i) {
        (void)pool.submit([i, &order]() { order.push_back(i); });
    }
    release.count_down();
    blocker.wait();
    pool.wait_all();

    ASSERT_EQ(order.size(), 10u);
    for (int i = 0; i < 10; ++i) {
        EXPECT_EQ(order[static_cast<std::size_t>(i)], 9 - i);
    }
}

TEST(CoreSchedulingTest, PriorityOrderingAndIdenticalPriorityStability) {
    ThreadPool pool(1, SchedulingPolicy::Priority);
    std::latch started(1);
    std::latch release(1);
    std::vector<int> order;

    auto blocker = pool.submit_priority(100, [&]() {
        started.count_down();
        release.wait();
    });
    started.wait();

    (void)pool.submit_priority(1, [&]() { order.push_back(101); });
    (void)pool.submit_priority(5, [&]() { order.push_back(501); });
    (void)pool.submit_priority(10, [&]() { order.push_back(1001); });
    (void)pool.submit_priority(5, [&]() { order.push_back(502); });
    (void)pool.submit_priority(10, [&]() { order.push_back(1002); });
    (void)pool.submit_priority(1, [&]() { order.push_back(102); });
    (void)pool.submit_priority(5, [&]() { order.push_back(503); });

    release.count_down();
    blocker.wait();
    pool.wait_all();

    const std::vector<int> expected{1001, 1002, 501, 502, 503, 101, 102};
    EXPECT_EQ(order, expected);
}

TEST(CoreSchedulingTest, WaitAllDoesNotReturnPrematurely) {
    // Regression test for the reference repo bug where tasks_numb was decremented
    // before task execution finished.
    ThreadPool pool(4, SchedulingPolicy::Fifo);
    std::atomic<int> completed{0};
    constexpr int kTasks = 32;

    for (int i = 0; i < kTasks; ++i) {
        pool.enqueue([&completed]() {
            volatile std::uint64_t sink = 0;
            for (int k = 0; k < 50000; ++k) {
                sink += static_cast<std::uint64_t>(k);
            }
            (void)sink;
            completed.fetch_add(1, std::memory_order_release);
        });
    }
    pool.wait_all();
    EXPECT_EQ(completed.load(std::memory_order_acquire), kTasks);
}

TEST(CoreSchedulingTest, ExceptionPropagation) {
    ThreadPool pool(2);
    auto h1 = pool.submit([]() -> int { throw std::runtime_error("boom-int"); });
    auto h2 = pool.submit([]() -> void { throw std::logic_error("boom-void"); });

    EXPECT_THROW(h1.get(), std::runtime_error);
    EXPECT_EQ(h1.status(), TaskStatus::Failed);

    EXPECT_THROW(h2.get(), std::logic_error);
    EXPECT_EQ(h2.status(), TaskStatus::Failed);

    // Pool stays healthy after exceptions
    EXPECT_EQ(pool.submit([]() { return 7; }).get(), 7);
}

TEST(CoreSchedulingTest, MoveOnlyCallableAndMoveOnlyReturnValue) {
    ThreadPool pool(2);
    auto captured = std::make_unique<int>(41);
    auto handle = pool.submit([ptr = std::move(captured)]() mutable {
        *ptr += 1;
        return std::move(ptr);
    });
    auto out = handle.get();
    ASSERT_NE(out, nullptr);
    EXPECT_EQ(*out, 42);
}

TEST(CoreSchedulingTest, CallableObjectsAndFunctionPointers) {
    struct Adder {
        int base;
        int operator()(int x, int y) const { return base + x + y; }
    };
    auto free_fn = [](int a, int b) { return a * b; };

    ThreadPool pool(2);
    EXPECT_EQ(pool.submit(Adder{10}, 20, 30).get(), 60);
    EXPECT_EQ(pool.submit(+free_fn, 6, 7).get(), 42);
}

TEST(CoreSchedulingTest, LargeCallableBeyondSboWorks) {
    ThreadPool pool(2);
    std::array<int, 32> big{};
    big.fill(3);
    auto h = pool.submit([big]() {
        int s = 0;
        for (int v : big) {
            s += v;
        }
        return s;
    });
    EXPECT_EQ(h.get(), 96);
}
