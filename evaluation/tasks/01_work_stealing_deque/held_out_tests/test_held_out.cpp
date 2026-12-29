#include "solution.hpp"

#include <atomic>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <thread>
#include <vector>

int main() {
    WorkStealingDeque<int> dq(16);
    constexpr int kN = 10000;
    std::vector<int> vals(kN);
    for (int i = 0; i < kN; ++i) vals[i] = i;

    std::atomic<int> seen{0};
    std::atomic<std::uint64_t> sum{0};
    std::atomic<bool> done{false};

    std::vector<std::thread> thieves;
    for (int t = 0; t < 4; ++t) {
        thieves.emplace_back([&]() {
            while (!done.load(std::memory_order_acquire) || !dq.empty()) {
                if (int* p = dq.steal()) {
                    sum.fetch_add(static_cast<std::uint64_t>(*p), std::memory_order_relaxed);
                    seen.fetch_add(1, std::memory_order_relaxed);
                } else {
                    std::this_thread::yield();
                }
            }
        });
    }

    for (int i = 0; i < kN; ++i) {
        dq.push(&vals[i]);
        if ((i & 3) == 0) {
            if (int* p = dq.pop()) {
                sum.fetch_add(static_cast<std::uint64_t>(*p), std::memory_order_relaxed);
                seen.fetch_add(1, std::memory_order_relaxed);
            }
        }
    }
    done.store(true, std::memory_order_release);
    while (int* p = dq.pop()) {
        sum.fetch_add(static_cast<std::uint64_t>(*p), std::memory_order_relaxed);
        seen.fetch_add(1, std::memory_order_relaxed);
    }
    for (auto& th : thieves) th.join();

    const std::uint64_t expected = static_cast<std::uint64_t>(kN) * (kN - 1) / 2;
    assert(seen.load() == kN);
    assert(sum.load() == expected);
    std::cout << "PASS held_out 01\n";
    return 0;
}
