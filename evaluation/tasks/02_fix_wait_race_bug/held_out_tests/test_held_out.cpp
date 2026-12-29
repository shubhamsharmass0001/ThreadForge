#include "solution.hpp"

#include <atomic>
#include <cassert>
#include <chrono>
#include <iostream>
#include <thread>

int main() {
    // 1. Repeat barrier stress
    for (int iter = 0; iter < 10; ++iter) {
        MiniPool pool(4);
        std::atomic<int> done{0};
        for (int i = 0; i < 16; ++i) {
            pool.push([&]() {
                std::this_thread::sleep_for(std::chrono::milliseconds(3));
                done.fetch_add(1, std::memory_order_release);
            });
        }
        pool.wait_all();
        assert(done.load(std::memory_order_acquire) == 16);
    }

    // 2. Destructor drains queued tasks without dropping them
    std::atomic<int> drained{0};
    {
        MiniPool pool(2);
        for (int i = 0; i < 100; ++i) {
            pool.push([&]() { drained.fetch_add(1, std::memory_order_relaxed); });
        }
    }
    assert(drained.load() == 100);
    std::cout << "PASS held_out 02\n";
    return 0;
}
