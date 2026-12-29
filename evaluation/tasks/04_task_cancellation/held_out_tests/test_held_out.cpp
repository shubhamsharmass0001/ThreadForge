#include "solution.hpp"

#include <atomic>
#include <cassert>
#include <iostream>

int main() {
    CancellationSource src;
    auto tok = src.token();
    std::atomic<int> hits{0};
    tok.on_cancel([&]() { hits.fetch_add(1); });
    assert(src.request_cancel());
    assert(!src.request_cancel());
    assert(tok.is_cancelled());
    assert(hits.load() == 1);

    // Late callback runs immediately
    tok.on_cancel([&]() { hits.fetch_add(1); });
    assert(hits.load() == 2);

    bool threw = false;
    try {
        tok.throw_if_cancelled();
    } catch (const TaskCancelledError&) {
        threw = true;
    }
    assert(threw);

    // Cooperative cancel while Running
    CancellableTaskState running;
    assert(running.try_start());
    assert(running.cancel());
    assert(running.token().is_cancelled());
    assert(running.status() == TaskState::Running);
    std::cout << "PASS held_out 04\n";
    return 0;
}
