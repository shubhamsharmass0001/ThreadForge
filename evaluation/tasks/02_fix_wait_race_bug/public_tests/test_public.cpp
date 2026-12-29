#include "solution.hpp"

#include <atomic>
#include <cassert>
#include <chrono>
#include <iostream>
#include <thread>

int main() {
    MiniPool pool(4);
    std::atomic<int> done{0};
    for (int i = 0; i < 20; ++i) {
        pool.push([&]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            done.fetch_add(1, std::memory_order_release);
        });
    }
    pool.wait_all();
    assert(done.load(std::memory_order_acquire) == 20);
    std::cout << "PASS public 02\n";
    return 0;
}
