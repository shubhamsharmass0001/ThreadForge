#include "reference_pool_adapter.hpp"

// Missing transitive includes required by CppThreadPool.hxx on GCC 13.
#include <stdexcept>
#include <vector>

#include <CppThreadPool/CppThreadPool.hxx>

namespace threadforge::bench {

struct ReferencePoolAdapter::Impl {
    CppThreadPool::Fifo pool;
    explicit Impl(std::size_t workers) : pool(workers) {}
};

ReferencePoolAdapter::ReferencePoolAdapter(std::size_t workers)
    : impl_(std::make_unique<Impl>(workers)) {}

ReferencePoolAdapter::~ReferencePoolAdapter() = default;

std::future<void> ReferencePoolAdapter::push(std::function<void()> fn) {
    return impl_->pool.push(std::move(fn));
}

} // namespace threadforge::bench
