#pragma once

#include <cstddef>
#include <functional>

template <typename Signature>
class MoveOnlyFn;

template <typename R, typename... Args>
class MoveOnlyFn<R(Args...)> {
  public:
    MoveOnlyFn() = default;
    template <typename F>
    MoveOnlyFn(F&& /*fn*/) {}
    MoveOnlyFn(const MoveOnlyFn&) = delete;
    MoveOnlyFn& operator=(const MoveOnlyFn&) = delete;
    MoveOnlyFn(MoveOnlyFn&&) noexcept = default;
    MoveOnlyFn& operator=(MoveOnlyFn&&) noexcept = default;
    explicit operator bool() const noexcept { return false; }
    R operator()(Args... /*args*/) { throw std::bad_function_call(); }
};
