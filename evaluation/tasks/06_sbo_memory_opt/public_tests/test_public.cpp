#include "solution.hpp"

#include <cassert>
#include <iostream>
#include <memory>

int main() {
    auto ptr = std::make_unique<int>(41);
    MoveOnlyFn<int()> fn = [p = std::move(ptr)]() mutable { return *p + 1; };
    assert(static_cast<bool>(fn));
    MoveOnlyFn<int()> moved = std::move(fn);
    assert(!static_cast<bool>(fn));
    assert(moved() == 42);
    std::cout << "PASS public 06\n";
    return 0;
}
