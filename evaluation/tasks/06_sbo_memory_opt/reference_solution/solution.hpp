#pragma once

#include <cstddef>
#include <functional>
#include <new>
#include <type_traits>
#include <utility>

template <typename Signature, std::size_t InlineCapacity = 48>
class MoveOnlyFn;

template <typename R, typename... Args, std::size_t InlineCapacity>
class MoveOnlyFn<R(Args...), InlineCapacity> {
  public:
    MoveOnlyFn() noexcept = default;

    template <typename F>
        requires(!std::is_same_v<std::decay_t<F>, MoveOnlyFn> &&
                 std::is_invocable_r_v<R, std::decay_t<F>&, Args...>)
    MoveOnlyFn(F&& fn) {
        using Fn = std::decay_t<F>;
        if constexpr (sizeof(Fn) <= InlineCapacity && alignof(Fn) <= alignof(Storage) &&
                      std::is_nothrow_move_constructible_v<Fn>) {
            new (&storage_) Fn(std::forward<F>(fn));
            vtable_ = &kInline<Fn>;
        } else {
            auto* heap = new Fn(std::forward<F>(fn));
            new (&storage_) Fn*(heap);
            vtable_ = &kHeap<Fn>;
        }
    }

    MoveOnlyFn(const MoveOnlyFn&) = delete;
    MoveOnlyFn& operator=(const MoveOnlyFn&) = delete;

    MoveOnlyFn(MoveOnlyFn&& other) noexcept {
        if (other.vtable_) {
            other.vtable_->move_to(&other.storage_, &storage_);
            vtable_ = other.vtable_;
            other.vtable_ = nullptr;
        }
    }

    MoveOnlyFn& operator=(MoveOnlyFn&& other) noexcept {
        if (this != &other) {
            reset();
            if (other.vtable_) {
                other.vtable_->move_to(&other.storage_, &storage_);
                vtable_ = other.vtable_;
                other.vtable_ = nullptr;
            }
        }
        return *this;
    }

    ~MoveOnlyFn() { reset(); }

    explicit operator bool() const noexcept { return vtable_ != nullptr; }

    R operator()(Args... args) {
        if (!vtable_) throw std::bad_function_call();
        return vtable_->invoke(&storage_, std::forward<Args>(args)...);
    }

  private:
    struct alignas(std::max_align_t) Storage {
        unsigned char bytes[InlineCapacity];
    };
    struct VTable {
        R (*invoke)(Storage*, Args&&...);
        void (*move_to)(Storage*, Storage*) noexcept;
        void (*destroy)(Storage*) noexcept;
    };

    void reset() noexcept {
        if (vtable_) {
            vtable_->destroy(&storage_);
            vtable_ = nullptr;
        }
    }

    template <typename Fn>
    static inline const VTable kInline{
        [](Storage* s, Args&&... args) -> R {
            return std::invoke(*std::launder(reinterpret_cast<Fn*>(s->bytes)),
                               std::forward<Args>(args)...);
        },
        [](Storage* src, Storage* dst) noexcept {
            auto* p = std::launder(reinterpret_cast<Fn*>(src->bytes));
            new (dst->bytes) Fn(std::move(*p));
            p->~Fn();
        },
        [](Storage* s) noexcept { std::launder(reinterpret_cast<Fn*>(s->bytes))->~Fn(); },
    };

    template <typename Fn>
    static inline const VTable kHeap{
        [](Storage* s, Args&&... args) -> R {
            return std::invoke(**std::launder(reinterpret_cast<Fn**>(s->bytes)),
                               std::forward<Args>(args)...);
        },
        [](Storage* src, Storage* dst) noexcept {
            new (dst->bytes) Fn*(*std::launder(reinterpret_cast<Fn**>(src->bytes)));
        },
        [](Storage* s) noexcept { delete *std::launder(reinterpret_cast<Fn**>(s->bytes)); },
    };

    Storage storage_{};
    const VTable* vtable_ = nullptr;
};
