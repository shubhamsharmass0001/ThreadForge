#include <gtest/gtest.h>
#include <threadforge/threadforge.hpp>

#include <atomic>
#include <thread>
#include <vector>

using namespace threadforge;

TEST(StressAndMetricsTest, HighContentionConcurrentSubmissionAllPolicies) {
    for (SchedulingPolicy policy : {SchedulingPolicy::Fifo, SchedulingPolicy::Lifo,
                                    SchedulingPolicy::Priority, SchedulingPolicy::WorkStealing}) {
        ThreadPool pool(4, policy);
        constexpr int kProducers = 4;
        constexpr int kTasksPerProducer = 500;
        std::atomic<std::uint64_t> total{0};

        std::vector<std::jthread> producers;
        producers.reserve(kProducers);
        for (int p = 0; p < kProducers; ++p) {
            producers.emplace_back([&, p]() {
                for (int i = 0; i < kTasksPerProducer; ++i) {
                    const int val = p * kTasksPerProducer + i;
                    pool.enqueue_with_options(
                        TaskOptions::with_priority(i % 7),
                        [&total, val]() {
                            total.fetch_add(static_cast<std::uint64_t>(val),
                                            std::memory_order_relaxed);
                        });
                }
            });
        }
        for (auto& pr : producers) {
            pr.join();
        }
        pool.wait_all();

        constexpr std::uint64_t n = kProducers * kTasksPerProducer;
        EXPECT_EQ(total.load(), n * (n - 1) / 2);

        const auto m = pool.metrics();
        EXPECT_EQ(m.total_submitted, n);
        EXPECT_EQ(m.completed_tasks, n);
        EXPECT_EQ(m.failed_tasks, 0u);
        EXPECT_EQ(m.queue_depth, 0u);
        EXPECT_GT(m.throughput_tasks_per_sec, 0.0);
        EXPECT_GE(m.p99_exec_time_ns, m.p50_exec_time_ns);
    }
}

TEST(StressAndMetricsTest, RepeatedInitAndDestroy) {
    for (int iter = 0; iter < 15; ++iter) {
        ThreadPool pool(4, iter % 2 == 0 ? SchedulingPolicy::Fifo : SchedulingPolicy::WorkStealing);
        std::atomic<int> count{0};
        for (int i = 0; i < 50; ++i) {
            pool.enqueue([&count]() { count.fetch_add(1, std::memory_order_relaxed); });
        }
        pool.wait_all();
        EXPECT_EQ(count.load(), 50);
    }
}

TEST(StressAndMetricsTest, NestedTaskGroupSubmissionDoesNotDeadlock) {
    ThreadPool pool(2, SchedulingPolicy::Fifo);
    auto outer = pool.submit([&]() {
        TaskGroup<int> inner(pool);
        for (int i = 1; i <= 10; ++i) {
            inner.add([i]() { return i; });
        }
        int sum = 0;
        for (int v : inner.get_all()) {
            sum += v;
        }
        return sum;
    });

    EXPECT_EQ(outer.get(), 55);
    pool.wait_all();
}

TEST(StressAndMetricsTest, MetricsJsonContainsExpectedFields) {
    ThreadPool pool(2);
    auto ok = pool.submit([]() { return 1; });
    auto fail = pool.submit([]() { throw std::runtime_error("x"); });
    EXPECT_EQ(ok.get(), 1);
    EXPECT_THROW(fail.get(), std::runtime_error);
    pool.wait_all();

    const std::string json = pool.metrics().to_json();
    EXPECT_NE(json.find("\"completed_tasks\": 1"), std::string::npos);
    EXPECT_NE(json.find("\"failed_tasks\": 1"), std::string::npos);
    EXPECT_NE(json.find("\"p95_exec_time_ns\""), std::string::npos);
}
