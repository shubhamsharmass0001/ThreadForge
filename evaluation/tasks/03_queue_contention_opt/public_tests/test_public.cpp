#include "solution.hpp"

#include <atomic>
#include <cassert>
#include <iostream>

int main() {
    ShardedTaskPool pool(4);
    std::atomic<int> done{0};
    for (int i = 0; i < 1000; ++i) {
        pool.submit([&]() { done.fetch_add(1, std::memory_order_relaxed); });
    }
    pool.wait_all();
    assert(done.load() == 1000);
    std::cout << "PASS public 03\n";
    return 0;
}
