#pragma once

#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

template <typename T>
class WorkStealingDeque {
  public:
    explicit WorkStealingDeque(std::size_t initial_capacity = 64) : buffer_(nullptr) {
        const std::size_t cap = std::bit_ceil(initial_capacity < 16 ? 16 : initial_capacity);
        auto arr = std::make_unique<CircularArray>(cap);
        buffer_.store(arr.get(), std::memory_order_relaxed);
        retired_.push_back(std::move(arr));
    }

    void push(T* item) {
        const std::int64_t b = bottom_.load(std::memory_order_relaxed);
        const std::int64_t t = top_.load(std::memory_order_acquire);
        CircularArray* a = buffer_.load(std::memory_order_relaxed);
        if (b - t > static_cast<std::int64_t>(a->cap) - 1) {
            auto next = std::make_unique<CircularArray>(a->cap * 2);
            for (std::int64_t i = t; i < b; ++i) {
                next->put(i, a->get(i));
            }
            a = next.get();
            retired_.push_back(std::move(next));
            buffer_.store(a, std::memory_order_release);
        }
        a->put(b, item);
        std::atomic_thread_fence(std::memory_order_release);
        bottom_.store(b + 1, std::memory_order_relaxed);
    }

    T* pop() {
        const std::int64_t b = bottom_.load(std::memory_order_relaxed) - 1;
        CircularArray* a = buffer_.load(std::memory_order_relaxed);
        bottom_.store(b, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_seq_cst);
        std::int64_t t = top_.load(std::memory_order_relaxed);
        if (t <= b) {
            T* item = a->get(b);
            if (t == b) {
                if (!top_.compare_exchange_strong(t, t + 1, std::memory_order_seq_cst,
                                                  std::memory_order_relaxed)) {
                    item = nullptr;
                }
                bottom_.store(b + 1, std::memory_order_relaxed);
            }
            return item;
        }
        bottom_.store(b + 1, std::memory_order_relaxed);
        return nullptr;
    }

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

    std::size_t approx_size() const noexcept {
        const auto b = bottom_.load(std::memory_order_relaxed);
        const auto t = top_.load(std::memory_order_relaxed);
        return b > t ? static_cast<std::size_t>(b - t) : 0;
    }

    bool empty() const noexcept { return approx_size() == 0; }

  private:
    struct CircularArray {
        std::size_t cap;
        std::size_t mask;
        std::unique_ptr<std::atomic<T*>[]> slots;
        explicit CircularArray(std::size_t c)
            : cap(c), mask(c - 1), slots(std::make_unique<std::atomic<T*>[]>(c)) {
            for (std::size_t i = 0; i < c; ++i) slots[i].store(nullptr, std::memory_order_relaxed);
        }
        T* get(std::int64_t i) const noexcept {
            return slots[static_cast<std::size_t>(i) & mask].load(std::memory_order_relaxed);
        }
        void put(std::int64_t i, T* v) noexcept {
            slots[static_cast<std::size_t>(i) & mask].store(v, std::memory_order_relaxed);
        }
    };

    alignas(64) std::atomic<std::int64_t> top_{0};
    alignas(64) std::atomic<std::int64_t> bottom_{0};
    alignas(64) std::atomic<CircularArray*> buffer_;
    std::vector<std::unique_ptr<CircularArray>> retired_;
};
