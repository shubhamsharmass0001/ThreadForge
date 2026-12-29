#pragma once

#include "threadforge/types.hpp"

#include <atomic>
#include <bit>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace threadforge {

/**
 * Lock-free dynamic Chase-Lev work-stealing deque for pointer payloads.
 *
 * Implements the memory-ordering protocol of:
 *   Le, Pop, Cohen, Nardelli (PPoPP 2013),
 *   "Correct and Efficient Work-Stealing for Weak Memory Models".
 *
 * Concurrency contract:
 *   - Exactly one owner thread may call push() and pop() (LIFO end = bottom).
 *   - Any number of thief threads may concurrently call steal() (FIFO end = top).
 *   - Superseded backing arrays are retained until destruction so concurrent
 *     thieves never dereference freed storage (zero hazard-pointer overhead,
 *     strictly TSan-clean, O(log max_depth) total retired buffers).
 */
template <typename T>
class WorkStealingDeque {
  public:
    explicit WorkStealingDeque(std::size_t initial_capacity = 256)
        : buffer_(nullptr) {
        const std::size_t cap = std::bit_ceil(initial_capacity < 16 ? 16 : initial_capacity);
        auto initial = std::make_unique<CircularArray>(cap);
        buffer_.store(initial.get(), std::memory_order_relaxed);
        owned_arrays_.push_back(std::move(initial));
    }

    WorkStealingDeque(const WorkStealingDeque&) = delete;
    WorkStealingDeque& operator=(const WorkStealingDeque&) = delete;
    WorkStealingDeque(WorkStealingDeque&&) = delete;
    WorkStealingDeque& operator=(WorkStealingDeque&&) = delete;
    ~WorkStealingDeque() = default;

    /// Owner thread only: pushes item at the bottom (LIFO end).
    void push(T* item) {
        const std::int64_t b = bottom_.load(std::memory_order_relaxed);
        const std::int64_t t = top_.load(std::memory_order_acquire);
        CircularArray* a = buffer_.load(std::memory_order_relaxed);

        if (b - t > static_cast<std::int64_t>(a->capacity()) - 1) {
            a = grow(a, t, b);
        }

        a->put(b, item);
        std::atomic_thread_fence(std::memory_order_release);
        bottom_.store(b + 1, std::memory_order_relaxed);
    }

    /// Owner thread only: pops item from the bottom (LIFO end). Returns nullptr if empty.
    T* pop() {
        const std::int64_t b = bottom_.load(std::memory_order_relaxed) - 1;
        CircularArray* a = buffer_.load(std::memory_order_relaxed);
        bottom_.store(b, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_seq_cst);
        std::int64_t t = top_.load(std::memory_order_relaxed);

        if (t <= b) {
            T* item = a->get(b);
            if (t == b) {
                // Single remaining element: race with thieves via CAS on top_.
                if (!top_.compare_exchange_strong(t, t + 1, std::memory_order_seq_cst,
                                                  std::memory_order_relaxed)) {
                    item = nullptr;
                }
                bottom_.store(b + 1, std::memory_order_relaxed);
            }
            return item;
        }

        // Deque was empty.
        bottom_.store(b + 1, std::memory_order_relaxed);
        return nullptr;
    }

    /// Any thread: steals item from the top (FIFO end). Returns nullptr if empty or contended.
    T* steal() {
        std::int64_t t = top_.load(std::memory_order_acquire);
        std::atomic_thread_fence(std::memory_order_seq_cst);
        const std::int64_t b = bottom_.load(std::memory_order_acquire);

        if (t < b) {
            CircularArray* a = buffer_.load(std::memory_order_acquire);
            T* item = a->get(t);
            if (!top_.compare_exchange_strong(t, t + 1, std::memory_order_seq_cst,
                                              std::memory_order_relaxed)) {
                return nullptr;
            }
            return item;
        }
        return nullptr;
    }

    /// Approximate size (safe from any thread).
    std::size_t approx_size() const noexcept {
        const std::int64_t b = bottom_.load(std::memory_order_relaxed);
        const std::int64_t t = top_.load(std::memory_order_relaxed);
        return b > t ? static_cast<std::size_t>(b - t) : 0;
    }

    bool empty() const noexcept { return approx_size() == 0; }

  private:
    class CircularArray {
      public:
        explicit CircularArray(std::size_t cap)
            : capacity_(cap), mask_(cap - 1), slots_(std::make_unique<std::atomic<T*>[]>(cap)) {
            assert((cap & (cap - 1)) == 0);
            for (std::size_t i = 0; i < cap; ++i) {
                slots_[i].store(nullptr, std::memory_order_relaxed);
            }
        }

        std::size_t capacity() const noexcept { return capacity_; }

        T* get(std::int64_t index) const noexcept {
            return slots_[static_cast<std::size_t>(index) & mask_].load(std::memory_order_relaxed);
        }

        void put(std::int64_t index, T* value) noexcept {
            slots_[static_cast<std::size_t>(index) & mask_].store(value, std::memory_order_relaxed);
        }

      private:
        std::size_t capacity_;
        std::size_t mask_;
        std::unique_ptr<std::atomic<T*>[]> slots_;
    };

    CircularArray* grow(CircularArray* old_arr, std::int64_t t, std::int64_t b) {
        auto next = std::make_unique<CircularArray>(old_arr->capacity() * 2);
        for (std::int64_t i = t; i < b; ++i) {
            next->put(i, old_arr->get(i));
        }
        CircularArray* next_ptr = next.get();
        owned_arrays_.push_back(std::move(next));
        buffer_.store(next_ptr, std::memory_order_release);
        return next_ptr;
    }

    alignas(kCacheLineSize) std::atomic<std::int64_t> top_{0};
    alignas(kCacheLineSize) std::atomic<std::int64_t> bottom_{0};
    alignas(kCacheLineSize) std::atomic<CircularArray*> buffer_;

    // Owner-only vector keeping retired buffers alive until deque destruction.
    std::vector<std::unique_ptr<CircularArray>> owned_arrays_;
};

} // namespace threadforge
