#include "solution.hpp"

#include <cassert>
#include <iostream>

int main() {
    AgingConfig cfg;
    cfg.enabled = false;
    AgingPriorityQueue<int> q(cfg);
    auto t0 = std::chrono::steady_clock::now();
    q.push(1, 5, t0);
    q.push(2, 10, t0);
    q.push(3, 5, t0);
    assert(q.pop(t0) == 2);
    assert(q.pop(t0) == 1);
    assert(q.pop(t0) == 3);
    std::cout << "PASS public 05\n";
    return 0;
}
