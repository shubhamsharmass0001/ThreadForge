#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>

namespace threadforge {

template <typename Signature, std::size_t InlineCapacity = 48>
class MoveOnlyFunction;

/**
 * Lightweight move-only type-erased callable with Small Buffer Optimization (SBO).
 * Avoids heap allocation for callables fitting in InlineCapacity bytes with
 * alignment <= alignof(std::max_align_t), and accepts move-only captures
 * such as std::unique_ptr or std::packaged_task.
 */
template <typename R, typename... Args, std::size_t InlineCapacity>
class MoveOnlyFunction<R(Args...), InlineCapacity> {
  public:
    static_assert(InlineCapacity >= sizeof(void*), "InlineCapacity must hold at least a pointer");

    MoveOnlyFunction() noexcept = default;
    MoveOnlyFunction(std::nullptr_t) noexcept {}

    template <typename F>
        requires(!std::is_same_v<std::decay_t<F>, MoveOnlyFunction> &&
                 std::is_invocable_r_v<R, std::decay_t<F>&, Args...>)
    MoveOnlyFunction(F&& fn) {
        using Fn = std::decay_t<F>;
        if constexpr (kFitsInline<Fn>) {
            new (&storage_) Fn(std::forward<F>(fn));
            vtable_ = &kInlineVTable<Fn>;
        } else {
            auto* heap_ptr = new Fn(std::forward<F>(fn));
            new (&storage_) Fn*(heap_ptr);
            vtable_ = &kHeapVTable<Fn>;
        }
    }

    MoveOnlyFunction(const MoveOnlyFunction&) = delete;
    MoveOnlyFunction& operator=(const MoveOnlyFunction&) = delete;

    MoveOnlyFunction(MoveOnlyFunction&& other) noexcept { move_from(other); }

    MoveOnlyFunction& operator=(MoveOnlyFunction&& other) noexcept {
        if (this != &other) {
            reset();
            move_from(other);
        }
        return *this;
    }

    MoveOnlyFunction& operator=(std::nullptr_t) noexcept {
        reset();
        return *this;
    }

    ~MoveOnlyFunction() { reset(); }

    explicit operator bool() const noexcept { return vtable_ != nullptr; }

    R operator()(Args... args) {
        if (!vtable_) {
            throw std::bad_function_call();
        }
        return vtable_->invoke(&storage_, std::forward<Args>(args)...);
    }

    void reset() noexcept {
        if (vtable_) {
            vtable_->destroy(&storage_);
            vtable_ = nullptr;
        }
    }

    void swap(MoveOnlyFunction& other) noexcept {
        if (this == &other) {
            return;
        }
        MoveOnlyFunction tmp(std::move(*this));
        *this = std::move(other);
        other = std::move(tmp);
    }

  private:
    struct alignas(std::max_align_t) Storage {
        unsigned char bytes[InlineCapacity];
    };

    struct VTable {
        R (*invoke)(Storage*, Args&&...);
        void (*move_to)(Storage* src, Storage* dst) noexcept;
        void (*destroy)(Storage*) noexcept;
    };

    template <typename Fn>
    static constexpr bool kFitsInline =
        sizeof(Fn) <= InlineCapacity && alignof(Fn) <= alignof(Storage) &&
        std::is_nothrow_move_constructible_v<Fn>;

    template <typename Fn>
    static inline const VTable kInlineVTable{
        [](Storage* s, Args&&... args) -> R {
            auto* ptr = std::launder(reinterpret_cast<Fn*>(s->bytes));
            return std::invoke(*ptr, std::forward<Args>(args)...);
        },
        [](Storage* src, Storage* dst) noexcept {
            auto* ptr = std::launder(reinterpret_cast<Fn*>(src->bytes));
            new (dst->bytes) Fn(std::move(*ptr));
            ptr->~Fn();
        },
        [](Storage* s) noexcept {
            auto* ptr = std::launder(reinterpret_cast<Fn*>(s->bytes));
            ptr->~Fn();
        },
    };

    template <typename Fn>
    static inline const VTable kHeapVTable{
        [](Storage* s, Args&&... args) -> R {
            auto* ptr = *std::launder(reinterpret_cast<Fn**>(s->bytes));
            return std::invoke(*ptr, std::forward<Args>(args)...);
        },
        [](Storage* src, Storage* dst) noexcept {
            auto* ptr = *std::launder(reinterpret_cast<Fn**>(src->bytes));
            new (dst->bytes) Fn*(ptr);
        },
        [](Storage* s) noexcept {
            auto* ptr = *std::launder(reinterpret_cast<Fn**>(s->bytes));
            delete ptr;
        },
    };

    void move_from(MoveOnlyFunction& other) noexcept {
        if (other.vtable_) {
            other.vtable_->move_to(&other.storage_, &storage_);
            vtable_ = other.vtable_;
            other.vtable_ = nullptr;
        }
    }

    Storage storage_{};
    const VTable* vtable_ = nullptr;
};

} // namespace threadforge
