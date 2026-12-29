#include "solution.hpp"

#include <cassert>
#include <iostream>

int main() {
    WorkStealingDeque<int> dq(16);
    int a = 1, b = 2, c = 3;
    dq.push(&a);
    dq.push(&b);
    dq.push(&c);
    assert(dq.pop() == &c);
    assert(dq.steal() == &a);
    assert(dq.pop() == &b);
    assert(dq.pop() == nullptr);
    assert(dq.steal() == nullptr);
    std::cout << "PASS public 01\n";
    return 0;
}
