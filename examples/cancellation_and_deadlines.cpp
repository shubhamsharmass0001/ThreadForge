#include <threadforge/threadforge.hpp>

#include <chrono>
#include <iostream>
#include <thread>

int main() {
    using namespace std::chrono_literals;
    threadforge::ThreadPool pool(2, threadforge::SchedulingPolicy::Fifo);

    // Cooperative running cancellation
    auto handle = pool.submit([](threadforge::CancellationToken token) -> int {
        int steps = 0;
        while (steps < 100) {
            token.throw_if_cancelled();
            std::this_thread::sleep_for(5ms);
            ++steps;
        }
        return steps;
    });

    // Waiting timeout does NOT cancel execution
    const auto wr = handle.wait_for(15ms);
    std::cout << "First wait_for result: " << threadforge::to_string(wr) << "\n";

    // Explicit cancellation stops the task cooperatively
    handle.cancel();
    try {
        (void)handle.get();
    } catch (const threadforge::TaskCancelledError& e) {
        std::cout << "Cancelled cleanly: " << e.what() << "\n";
    }

    // Expired deadline task
    auto blocker = pool.submit([]() { std::this_thread::sleep_for(40ms); });
    auto blocker2 = pool.submit([]() { std::this_thread::sleep_for(40ms); });
    auto expiring = pool.submit_with_options(
        threadforge::TaskOptions::with_timeout(10ms), []() { return 42; });

    blocker.wait();
    blocker2.wait();
    try {
        (void)expiring.get();
    } catch (const threadforge::TaskExpiredError& e) {
        std::cout << "Expired cleanly: " << e.what() << "\n";
    }

    pool.wait_all();
    return 0;
}
