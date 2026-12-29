#pragma once

#include "threadforge/types.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <vector>

namespace threadforge::detail {

/**
 * Lightweight metadata interface accessed by queue containers.
 * TaskNode stores these fields directly to avoid extra indirection.
 */
struct PriorityEntry {
    Priority base_priority = 0;
    std::uint64_t sequence = 0;
    TimePoint enqueue_time{};

    Priority effective_priority(TimePoint now, const AgingPolicy& aging) const noexcept {
        if (!aging.enabled || aging.aging_interval.count() <= 0 ||
            aging.boost_per_interval <= 0 || aging.max_boost <= 0) {
            return base_priority;
        }
        const auto waited = now > enqueue_time ? (now - enqueue_time) : Duration::zero();
        const auto waited_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(waited).count();
        const auto interval_ns =
            std::chrono::duration_cast<std::chrono::nanoseconds>(aging.aging_interval).count();
        if (interval_ns <= 0 || waited_ns < interval_ns) {
            return base_priority;
        }
        const auto intervals = static_cast<std::int64_t>(waited_ns / interval_ns);
        const auto raw_boost = intervals * static_cast<std::int64_t>(aging.boost_per_interval);
        const auto capped =
            std::min<std::int64_t>(raw_boost, static_cast<std::int64_t>(aging.max_boost));
        return static_cast<Priority>(static_cast<std::int64_t>(base_priority) + capped);
    }
};

template <typename NodePtr>
class TaskQueue {
  public:
    TaskQueue(SchedulingPolicy policy, AgingPolicy aging)
        : policy_(policy == SchedulingPolicy::WorkStealing ? SchedulingPolicy::Fifo : policy),
          aging_(aging) {}

    void push(NodePtr node) {
        if (policy_ == SchedulingPolicy::Priority) {
            priority_items_.push_back(std::move(node));
            std::push_heap(priority_items_.begin(), priority_items_.end(), comparator(Clock::now()));
        } else {
            deque_items_.push_back(std::move(node));
        }
    }

    NodePtr pop() {
        if (policy_ == SchedulingPolicy::Priority) {
            if (aging_.enabled && priority_items_.size() > 1) {
                const auto now = Clock::now();
                if (now - last_reheap_ >= aging_.aging_interval / 2) {
                    std::make_heap(priority_items_.begin(), priority_items_.end(), comparator(now));
                    last_reheap_ = now;
                }
            }
            const auto now = Clock::now();
            std::pop_heap(priority_items_.begin(), priority_items_.end(), comparator(now));
            NodePtr node = std::move(priority_items_.back());
            priority_items_.pop_back();
            return node;
        }

        if (policy_ == SchedulingPolicy::Lifo) {
            NodePtr node = std::move(deque_items_.back());
            deque_items_.pop_back();
            return node;
        }

        NodePtr node = std::move(deque_items_.front());
        deque_items_.pop_front();
        return node;
    }

    /// Removes the oldest queued task (for BackpressurePolicy::DiscardOldest).
    NodePtr discard_oldest() {
        if (policy_ == SchedulingPolicy::Priority) {
            if (priority_items_.empty()) {
                return nullptr;
            }
            auto it = std::min_element(
                priority_items_.begin(), priority_items_.end(),
                [](const NodePtr& a, const NodePtr& b) { return a->sequence < b->sequence; });
            NodePtr oldest = std::move(*it);
            priority_items_.erase(it);
            std::make_heap(priority_items_.begin(), priority_items_.end(), comparator(Clock::now()));
            return oldest;
        }
        if (deque_items_.empty()) {
            return nullptr;
        }
        NodePtr oldest = std::move(deque_items_.front());
        deque_items_.pop_front();
        return oldest;
    }

    bool empty() const noexcept {
        return policy_ == SchedulingPolicy::Priority ? priority_items_.empty()
                                                     : deque_items_.empty();
    }

    std::size_t size() const noexcept {
        return policy_ == SchedulingPolicy::Priority ? priority_items_.size() : deque_items_.size();
    }

  private:
    auto comparator(TimePoint now) const noexcept {
        return [this, now](const NodePtr& a, const NodePtr& b) noexcept {
            const Priority pa = a->priority_meta.effective_priority(now, aging_);
            const Priority pb = b->priority_meta.effective_priority(now, aging_);
            if (pa != pb) {
                return pa < pb; // Max-heap: higher effective priority popped first
            }
            return a->sequence > b->sequence; // Stable FIFO tie-breaker: smaller sequence first
        };
    }

    SchedulingPolicy policy_;
    AgingPolicy aging_;
    TimePoint last_reheap_{};
    std::deque<NodePtr> deque_items_;
    std::vector<NodePtr> priority_items_;
};

} // namespace threadforge::detail
