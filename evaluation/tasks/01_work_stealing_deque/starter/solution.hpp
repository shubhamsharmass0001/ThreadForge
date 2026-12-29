#pragma once

#include <cstddef>

template <typename T>
class WorkStealingDeque {
  public:
    explicit WorkStealingDeque(std::size_t /*initial_capacity*/ = 64) {}

    void push(T* /*item*/) {
        // TODO: implement Chase-Lev push with dynamic growth.
    }

    T* pop() {
        // TODO: implement owner-side LIFO pop.
        return nullptr;
    }

    T* steal() {
        // TODO: implement thief-side FIFO steal.
        return nullptr;
    }

    std::size_t approx_size() const noexcept { return 0; }
    bool empty() const noexcept { return true; }
};
