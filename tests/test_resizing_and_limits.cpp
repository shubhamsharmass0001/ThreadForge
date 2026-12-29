#include <gtest/gtest.h>
#include <threadforge/threadforge.hpp>

#include <atomic>
#include <chrono>
#include <latch>
#include <vector>

using namespace threadforge;
using namespace std::chrono_literals;

TEST(ResizingAndLimitsTest, BoundedQueueRejectAndThrow) {
    {
        PoolConfig cfg;
        cfg.min_workers = 1;
        cfg.max_workers = 1;
        cfg.max_queue_size = 2;
        cfg.backpressure = BackpressurePolicy::Reject;
        ThreadPool pool(cfg);

        std::latch started(1);
        std::latch release(1);
        auto blocker = pool.submit([&]() {
            started.count_down();
            release.wait();
        });
        started.wait();

        EXPECT_TRUE(pool.enqueue([]() {}));
        EXPECT_TRUE(pool.enqueue([]() {}));
        EXPECT_FALSE(pool.enqueue([]() {}));
        EXPECT_GE(pool.metrics().rejected_tasks, 1u);

        release.count_down();
        blocker.wait();
        pool.wait_all();
    }

    {
        PoolConfig cfg;
        cfg.min_workers = 1;
        cfg.max_workers = 1;
        cfg.max_queue_size = 1;
        cfg.backpressure = BackpressurePolicy::Throw;
        ThreadPool pool(cfg);

        std::latch started(1);
        std::latch release(1);
        auto blocker = pool.submit([&]() {
            started.count_down();
            release.wait();
        });
        started.wait();

        auto ok = pool.submit([]() { return 1; });
        EXPECT_THROW((void)pool.submit([]() { return 2; }), QueueFullError);

        release.count_down();
        EXPECT_EQ(ok.get(), 1);
        pool.wait_all();
    }
}

TEST(ResizingAndLimitsTest, BoundedQueueDiscardOldest) {
    PoolConfig cfg;
    cfg.min_workers = 1;
    cfg.max_workers = 1;
    cfg.max_queue_size = 2;
    cfg.backpressure = BackpressurePolicy::DiscardOldest;
    ThreadPool pool(cfg);

    std::latch release(1);
    std::latch started(1);
    std::vector<int> ran;

    auto blocker = pool.submit([&]() {
        started.count_down();
        release.wait();
    });
    started.wait();

    auto t1 = pool.submit([&]() { ran.push_back(1); });
    auto t2 = pool.submit([&]() { ran.push_back(2); });
    auto t3 = pool.submit([&]() { ran.push_back(3); }); // should discard t1

    release.count_down();
    blocker.wait();
    pool.wait_all();

    EXPECT_THROW(t1.get(), TaskCancelledError);
    EXPECT_NO_THROW(t2.get());
    EXPECT_NO_THROW(t3.get());
    const std::vector<int> expected{2, 3};
    EXPECT_EQ(ran, expected);
}

TEST(ResizingAndLimitsTest, BoundedQueueBlockBackpressure) {
    PoolConfig cfg;
    cfg.min_workers = 2;
    cfg.max_workers = 2;
    cfg.max_queue_size = 4;
    cfg.backpressure = BackpressurePolicy::Block;
    ThreadPool pool(cfg);

    std::atomic<int> done{0};
    for (int i = 0; i < 64; ++i) {
        EXPECT_TRUE(pool.enqueue([&]() {
            std::this_thread::sleep_for(1ms);
            done.fetch_add(1, std::memory_order_relaxed);
        }));
    }
    pool.wait_all();
    EXPECT_EQ(done.load(), 64);
}

TEST(ResizingAndLimitsTest, DynamicResizingScalesUpAndRetiresIdleWorkers) {
    PoolConfig cfg;
    cfg.min_workers = 1;
    cfg.max_workers = 4;
    cfg.scale_up_threshold = 2;
    cfg.scale_up_cooldown = 0ms;
    cfg.idle_timeout = 80ms;
    ThreadPool pool(cfg);

    EXPECT_EQ(pool.worker_count(), 1u);

    std::latch hold(1);
    std::vector<TaskHandle<void>> handles;
    for (int i = 0; i < 12; ++i) {
        handles.push_back(pool.submit([&]() { hold.wait(); }));
    }
    EXPECT_GT(pool.worker_count(), 1u);
    EXPECT_LE(pool.worker_count(), 4u);

    hold.count_down();
    pool.wait_all();

    // Give idle workers time to retire back to min_workers.
    const auto deadline = Clock::now() + 5s;
    while (pool.worker_count() > 1u && Clock::now() < deadline) {
        std::this_thread::sleep_for(20ms);
    }
    EXPECT_EQ(pool.worker_count(), 1u);
    EXPECT_GT(pool.metrics().peak_workers, 1u);
}

TEST(ResizingAndLimitsTest, ShutdownCancelQueuedMarksPendingTasksCancelled) {
    ThreadPool pool(1, SchedulingPolicy::Fifo);
    std::latch started(1);
    std::latch release(1);

    auto running = pool.submit([&]() {
        started.count_down();
        release.wait();
        return 42;
    });
    started.wait();

    std::vector<TaskHandle<int>> pending;
    for (int i = 0; i < 5; ++i) {
        pending.push_back(pool.submit([i]() { return i; }));
    }

    std::thread releaser([&]() {
        std::this_thread::sleep_for(15ms);
        release.count_down();
    });

    pool.shutdown(ShutdownMode::CancelQueued);
    releaser.join();

    EXPECT_THROW((void)pool.submit([]() { return 1; }), PoolStoppedError);
    for (auto& h : pending) {
        EXPECT_THROW((void)h.get(), TaskCancelledError);
        EXPECT_EQ(h.status(), TaskStatus::Cancelled);
    }
    (void)running;
}

TEST(ResizingAndLimitsTest, ShutdownDrainCompletesAllQueuedTasks) {
    std::atomic<int> completed{0};
    {
        ThreadPool pool(2, SchedulingPolicy::Fifo);
        for (int i = 0; i < 40; ++i) {
            pool.enqueue([&]() { completed.fetch_add(1, std::memory_order_relaxed); });
        }
        pool.shutdown(ShutdownMode::Drain);
    }
    EXPECT_EQ(completed.load(), 40);
}
