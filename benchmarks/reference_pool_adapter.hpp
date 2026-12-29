#pragma once

#include <cstddef>
#include <functional>
#include <future>
#include <memory>

namespace threadforge::bench {

/**
 * Thin C++17 compilation boundary around the unmodified reference repository
 * (andreacasalino/Cpp-Thread-Pool), which uses C++17 unscoped
 * std::memory_order::memory_order_* enumerators that do not compile under C++20.
 */
class ReferencePoolAdapter {
  public:
    explicit ReferencePoolAdapter(std::size_t workers);
    ~ReferencePoolAdapter();

    ReferencePoolAdapter(const ReferencePoolAdapter&) = delete;
    ReferencePoolAdapter& operator=(const ReferencePoolAdapter&) = delete;

    std::future<void> push(std::function<void()> fn);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace threadforge::bench
