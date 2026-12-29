#include "solution.hpp"

#include <cassert>
#include <iostream>

int main() {
    AgingConfig cfg;
    cfg.enabled = true;
    cfg.aging_interval = std::chrono::milliseconds(10);
    cfg.boost_per_interval = 5;
    cfg.max_boost = 20;

    AgingPriorityQueue<int> q(cfg);
    auto t0 = std::chrono::steady_clock::now();
    // Base 0 aged by 40ms => +20 (capped) => effective 20
    q.push(100, 0, t0);
    // Base 10 aged by 0ms => effective 10
    q.push(200, 10, t0 + std::chrono::milliseconds(40));
    // Base 100 aged by 0ms => effective 100 (cap prevents boost beyond 20!)
    q.push(300, 100, t0 + std::chrono::milliseconds(40));

    const auto now = t0 + std::chrono::milliseconds(40);
    assert(q.pop(now) == 300);
    assert(q.pop(now) == 100);
    assert(q.pop(now) == 200);
    assert(q.empty());
    std::cout << "PASS held_out 05\n";
    return 0;
}
