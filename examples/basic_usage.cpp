#include <threadforge/threadforge.hpp>

#include <iostream>
#include <memory>

int main() {
    threadforge::ThreadPool pool(4, threadforge::SchedulingPolicy::Fifo);

    // Basic typed return value
    auto square = pool.submit([](int x) { return x * x; }, 12);
    std::cout << "12^2 = " << square.get() << "\n";

    // Move-only callable and move-only return value
    auto payload = std::make_unique<int>(99);
    auto moved = pool.submit([p = std::move(payload)]() mutable {
        *p += 1;
        return std::move(p);
    });
    std::cout << "Moved result = " << *moved.get() << "\n";

    // TaskGroup batch execution
    threadforge::TaskGroup<int> group(pool);
    for (int i = 1; i <= 8; ++i) {
        group.add([i]() { return i * 10; });
    }
    int total = 0;
    for (int v : group.get_all()) {
        total += v;
    }
    std::cout << "Group sum = " << total << "\n";

    pool.wait_all();
    std::cout << "Metrics:\n" << pool.metrics().to_json() << "\n";
    return 0;
}
