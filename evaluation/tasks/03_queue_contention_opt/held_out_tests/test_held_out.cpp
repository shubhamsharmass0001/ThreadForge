#include "solution.hpp"

#include <atomic>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <thread>
#include <vector>

int main() {
    ShardedTaskPool pool(4);
    constexpr int kProducers = 4;
    constexpr int kPer = 10000;
    std::atomic<std::uint64_t> sum{0};

    std::vector<std::thread> producers;
    for (int p = 0; p < kProducers; ++p) {
        producers.emplace_back([&, p]() {
            for (int i = 0; i < kPer; ++i) {
                const std::uint64_t v = static_cast<std::uint64_t>(p * kPer + i);
                pool.submit([&sum, v]() { sum.fetch_add(v, std::memory_order_relaxed); });
            }
        });
    }
    for (auto& t : producers) t.join();
    pool.wait_all();

    constexpr std::uint64_t n = kProducers * kPer;
    assert(sum.load() == n * (n - 1) / 2);
    std::cout << "PASS held_out 03\n";
    return 0;
}
