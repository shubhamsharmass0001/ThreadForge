#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <utility>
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
    explicit AgingPriorityQueue(AgingConfig cfg = {}) : cfg_(cfg) {}

    void push(T value, std::int32_t priority, TimePoint enqueue_time) {
        items_.push_back(Item{std::move(value), priority, seq_++, enqueue_time});
    }

    T pop(TimePoint now) {
        auto best = items_.begin();
        std::int32_t best_eff = effective(*best, now);
        for (auto it = items_.begin() + 1; it != items_.end(); ++it) {
            const std::int32_t eff = effective(*it, now);
            if (eff > best_eff || (eff == best_eff && it->seq < best->seq)) {
                best = it;
                best_eff = eff;
            }
        }
        T out = std::move(best->value);
        items_.erase(best);
        return out;
    }

    bool empty() const noexcept { return items_.empty(); }
    std::size_t size() const noexcept { return items_.size(); }

  private:
    struct Item {
        T value;
        std::int32_t base_priority;
        std::uint64_t seq;
        TimePoint enqueue_time;
    };

    std::int32_t effective(const Item& item, TimePoint now) const noexcept {
        if (!cfg_.enabled || cfg_.aging_interval.count() <= 0 || cfg_.boost_per_interval <= 0 ||
            cfg_.max_boost <= 0 || now <= item.enqueue_time) {
            return item.base_priority;
        }
        const auto waited_ns =
            std::chrono::duration_cast<std::chrono::nanoseconds>(now - item.enqueue_time).count();
        const auto interval_ns =
            std::chrono::duration_cast<std::chrono::nanoseconds>(cfg_.aging_interval).count();
        const auto intervals = static_cast<std::int64_t>(waited_ns / interval_ns);
        const auto boost = std::min<std::int64_t>(intervals * cfg_.boost_per_interval, cfg_.max_boost);
        return static_cast<std::int32_t>(item.base_priority + boost);
    }

    AgingConfig cfg_;
    std::uint64_t seq_ = 0;
    std::vector<Item> items_;
};
