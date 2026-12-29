#include "solution.hpp"

#include <array>
#include <atomic>
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <memory>

static std::atomic<std::size_t> g_allocs{0};

void* operator new(std::size_t sz) {
    g_allocs.fetch_add(1, std::memory_order_relaxed);
    void* p = std::malloc(sz ? sz : 1);
    if (!p) throw std::bad_alloc();
    return p;
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

int main() {
    // Small callable MUST perform zero heap allocations.
    g_allocs.store(0);
    {
        int x = 10, y = 32;
        MoveOnlyFn<int(int)> small = [x, y](int z) { return x + y + z; };
        MoveOnlyFn<int(int)> moved = std::move(small);
        assert(moved(8) == 50);
    }
    assert(g_allocs.load() == 0);

    // Move-only unique_ptr capture fits in SBO (zero allocations for MoveOnlyFn itself).
    auto u = std::make_unique<int>(7);
    g_allocs.store(0);
    {
        MoveOnlyFn<int()> m = [p = std::move(u)]() mutable { return *p * 6; };
        assert(m() == 42);
    }
    assert(g_allocs.load() == 0);

    // Large callable (>48B) spills cleanly to heap.
    std::array<int, 20> big{};
    big.fill(2);
    MoveOnlyFn<int()> large = [big]() {
        int s = 0;
        for (int v : big) s += v;
        return s;
    };
    assert(large() == 40);

    std::cout << "PASS held_out 06\n";
    return 0;
}
