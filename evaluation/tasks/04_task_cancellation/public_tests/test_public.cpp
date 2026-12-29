#include "solution.hpp"

#include <cassert>
#include <iostream>

int main() {
    CancellableTaskState t;
    assert(t.status() == TaskState::Pending);
    assert(t.cancel());
    assert(t.status() == TaskState::Cancelled);
    assert(!t.try_start());
    std::cout << "PASS public 04\n";
    return 0;
}
