#include <gtest/gtest.h>
#include <threadforge/threadforge.hpp>

#include <atomic>
#include <chrono>
#include <latch>
#include <vector>

using namespace threadforge;
using namespace std::chrono_literals;

TEST(AdvancedFeaturesTest, CancelQueuedTaskSkipsExecution) {
    ThreadPool pool(1, SchedulingPolicy::Fifo);
    std::latch release(1);
    std::atomic<bool> executed{false};

    auto blocker = pool.submit([&]() { release.wait(); });
    auto target = pool.submit([&]() { executed.store(true); });

    EXPECT_TRUE(target.cancel());
    EXPECT_EQ(target.status(), TaskStatus::Cancelled);

    release.count_down();
    blocker.wait();
    EXPECT_THROW(target.get(), TaskCancelledError);
    EXPECT_FALSE(executed.load());

    pool.wait_all();
    EXPECT_EQ(pool.metrics().cancelled_tasks, 1u);
}

TEST(AdvancedFeaturesTest, CooperativeCancellationDuringExecution) {
    ThreadPool pool(2, SchedulingPolicy::Fifo);
    std::latch started(1);
    std::latch allow_finish(1);
    std::atomic<bool> observed_cancel{false};

    auto handle = pool.submit([&](CancellationToken token) -> int {
        started.count_down();
        allow_finish.wait();
        if (token.is_cancelled()) {
            observed_cancel.store(true);
            token.throw_if_cancelled();
        }
        return 123;
    });

    started.wait();
    EXPECT_TRUE(handle.cancel());
    allow_finish.count_down();

    EXPECT_THROW(handle.get(), TaskCancelledError);
    EXPECT_TRUE(observed_cancel.load());
    EXPECT_EQ(handle.status(), TaskStatus::Cancelled);
}

TEST(AdvancedFeaturesTest, WaitingTimeoutDistinctFromCancellation) {
    ThreadPool pool(1, SchedulingPolicy::Fifo);
    std::latch started(1);
    std::latch release(1);

    auto handle = pool.submit([&]() -> int {
        started.count_down();
        release.wait();
        return 999;
    });

    started.wait();
    EXPECT_EQ(handle.wait_for(15ms), WaitResult::Timeout);
    EXPECT_EQ(handle.status(), TaskStatus::Running);
    EXPECT_FALSE(handle.cancellation_token().is_cancelled());

    release.count_down();
    EXPECT_EQ(handle.wait_for(2s), WaitResult::Ready);
    EXPECT_EQ(handle.get(), 999);
}

TEST(AdvancedFeaturesTest, ExpiredQueuedTaskIsNotExecuted) {
    ThreadPool pool(1, SchedulingPolicy::Fifo);
    std::latch release(1);
    std::atomic<bool> executed{false};

    auto blocker = pool.submit([&]() { release.wait(); });
    auto expired = pool.submit_with_options(
        TaskOptions::with_deadline(Clock::now() - 10ms), [&]() {
            executed.store(true);
            return 1;
        });

    release.count_down();
    blocker.wait();
    EXPECT_THROW(expired.get(), TaskExpiredError);
    EXPECT_EQ(expired.status(), TaskStatus::Expired);
    EXPECT_FALSE(executed.load());
    EXPECT_EQ(pool.metrics().expired_tasks, 1u);
}

TEST(AdvancedFeaturesTest, PriorityAgingPreventsStarvation) {
    PoolConfig cfg;
    cfg.policy = SchedulingPolicy::Priority;
    cfg.min_workers = 1;
    cfg.max_workers = 1;
    cfg.aging.enabled = true;
    cfg.aging.aging_interval = 10ms;
    cfg.aging.boost_per_interval = 5;
    cfg.aging.max_boost = 50;

    ThreadPool pool(cfg);
    std::latch started(1);
    std::latch release(1);
    std::vector<int> order;

    auto blocker = pool.submit_priority(100, [&]() {
        started.count_down();
        release.wait();
    });
    started.wait();
    // Low priority task (base 0) submitted early; wait > 4 intervals so effective >= 20.
    (void)pool.submit_priority(0, [&]() { order.push_back(1); });
    std::this_thread::sleep_for(65ms);
    // Medium priority task (base 10) submitted later; should run AFTER aged task!
    (void)pool.submit_priority(10, [&]() { order.push_back(2); });

    release.count_down();
    blocker.wait();
    pool.wait_all();

    ASSERT_EQ(order.size(), 2u);
    EXPECT_EQ(order[0], 1);
    EXPECT_EQ(order[1], 2);
}

TEST(AdvancedFeaturesTest, CancellationCallbacksInvokedOnce) {
    CancellationSource src;
    std::atomic<int> count{0};
    auto tok = src.token();
    tok.on_cancel([&]() { count.fetch_add(1); });

    EXPECT_TRUE(src.request_cancel());
    EXPECT_FALSE(src.request_cancel());
    EXPECT_EQ(count.load(), 1);

    // Late registration runs immediately.
    tok.on_cancel([&]() { count.fetch_add(1); });
    EXPECT_EQ(count.load(), 2);
}
