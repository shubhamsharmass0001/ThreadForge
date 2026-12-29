# Task 06: Move-Only Callable with Small Buffer Optimization (SBO)

Implement `MoveOnlyFn<R(Args...)>` in `solution.hpp` with `48` bytes of inline aligned storage.

## Requirements
- Non-copyable, move-constructible, move-assignable, default-constructible.
- Supports move-only captures (e.g., `std::unique_ptr`).
- Callables with `sizeof(Fn) <= 48`, `alignof(Fn) <= alignof(std::max_align_t)`, and nothrow move construction must perform **zero dynamic allocations** (`operator new` must not be called).
- Larger callables fall back transparently to heap storage without leaks.
- `explicit operator bool() const noexcept` and `R operator()(Args...)`.
