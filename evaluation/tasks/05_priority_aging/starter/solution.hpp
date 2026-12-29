#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <queue>
#include <vector>

using TimePoint = std::chrono::steady_clock::time_point;

struct AgingConfig {
    bool enabled = true;
    std::chrono::milliseconds aging_interval{10};
    std::int32_t boost_per_interval = 5;
    std::int32_t max_boost = 50;
};

template <typename T>
class AgingPriorityQueue {
  public:
    explicit AgingPriorityQueue(AgingConfig /*cfg*/ = {}) {}
    void push(T /*value*/, std::int32_t /*priority*/, TimePoint /*enqueue_time*/) {}
    T pop(TimePoint /*now*/) { return T{}; }
    bool empty() const noexcept { return true; }
    std::size_t size() const noexcept { return 0; }
};
