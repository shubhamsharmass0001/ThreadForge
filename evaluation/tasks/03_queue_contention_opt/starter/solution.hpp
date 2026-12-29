#pragma once

#include <atomic>
#include <cstddef>
#include <functional>

class ShardedTaskPool {
  public:
    explicit ShardedTaskPool(std::size_t /*workers*/) {}
    void submit(std::function<void()> /*fn*/) {
        // TODO: distribute across per-worker queues with stealing.
    }
    void wait_all() {}
};
