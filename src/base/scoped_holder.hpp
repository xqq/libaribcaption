/*
 * Copyright (C) 2021 magicxqq <xqq@xqq.im>. All rights reserved.
 *
 * This file is part of libaribcaption.
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

#ifndef ARIBCAPTION_SCOPED_HOLDER_HPP
#define ARIBCAPTION_SCOPED_HOLDER_HPP

#include <memory>
#include <type_traits>
#include <utility>

namespace aribcaption {

namespace internal {

template <class Deleter, bool UseEBO = std::is_empty_v<Deleter> && !std::is_final_v<Deleter>>
class DeleterStorage {
public:
    DeleterStorage() noexcept(std::is_nothrow_default_constructible_v<Deleter>) : deleter_{} {}
    explicit DeleterStorage(Deleter deleter) noexcept(std::is_nothrow_move_constructible_v<Deleter>)
        : deleter_(std::move(deleter)) {}

    Deleter& GetDeleter() noexcept { return deleter_; }
    const Deleter& GetDeleter() const noexcept { return deleter_; }

private:
    Deleter deleter_;
};

template <class Deleter>
class DeleterStorage<Deleter, true> : private Deleter {
public:
    DeleterStorage() noexcept(std::is_nothrow_default_constructible_v<Deleter>) : Deleter{} {}
    explicit DeleterStorage(Deleter deleter) noexcept(std::is_nothrow_move_constructible_v<Deleter>)
        : Deleter(std::move(deleter)) {}

    Deleter& GetDeleter() noexcept { return *this; }
    const Deleter& GetDeleter() const noexcept { return *this; }
};

}  // namespace internal

template <class T, class Deleter = void (*)(T)>
class ScopedHolder : private internal::DeleterStorage<Deleter> {
    using Storage = internal::DeleterStorage<Deleter>;
    static_assert(std::is_invocable_v<Deleter&, T>, "ScopedHolder Deleter must be invocable with T");

public:
    ScopedHolder() noexcept(std::is_nothrow_default_constructible_v<Deleter>) : Storage(), inner_{} {}

    template <class D = Deleter,
              std::enable_if_t<std::is_default_constructible_v<D> && !std::is_pointer_v<D>, int> = 0>
    explicit ScopedHolder(T inner) noexcept(std::is_nothrow_default_constructible_v<Deleter>)
        : Storage(), inner_(inner) {}

    ScopedHolder(T inner, Deleter deleter) noexcept(std::is_nothrow_move_constructible_v<Deleter>)
        : Storage(std::move(deleter)), inner_(inner) {}

    // Allow move construct
    ScopedHolder(ScopedHolder&& holder) noexcept(std::is_nothrow_move_constructible_v<Deleter>)
        : Storage(std::move(holder.GetDeleter())), inner_(holder.inner_) {
        holder.inner_ = T{};
        if constexpr (std::is_pointer_v<Deleter>) {
            holder.GetDeleter() = nullptr;
        }
    }

    ~ScopedHolder() noexcept {
        Destroy();
    }

    [[nodiscard]]
    T Get() const noexcept {
        return inner_;
    }

    operator T() const noexcept {
        return inner_;
    }

    T operator->() const noexcept {
        return inner_;
    }

    [[nodiscard]]
    T* GetAddressOf() noexcept {
        return std::addressof(inner_);
    }

    [[nodiscard]]
    T* ReleaseAndGetAddressOf() noexcept {
        Destroy();
        return std::addressof(inner_);
    }

    [[nodiscard]]
    T Take() noexcept {
        T inner = inner_;
        inner_ = T{};
        return inner;
    }

    void Reset(T new_inner = T{}) noexcept {
        if (inner_ != new_inner) {
            Destroy();
            inner_ = new_inner;
        }
    }

    ScopedHolder& operator=(T new_inner) noexcept {
        Reset(new_inner);
        return *this;
    }

    // Allow move assign
    ScopedHolder& operator=(ScopedHolder&& rhs) noexcept(std::is_nothrow_move_assignable_v<Deleter>) {
        if (this == &rhs) {
            return *this;
        }
        Destroy();
        inner_ = rhs.inner_;
        this->GetDeleter() = std::move(rhs.GetDeleter());
        rhs.inner_ = T{};
        if constexpr (std::is_pointer_v<Deleter>) {
            rhs.GetDeleter() = nullptr;
        }
        return *this;
    }

public:
    // Disallow copy and assign
    ScopedHolder(const ScopedHolder&) = delete;
    ScopedHolder& operator=(const ScopedHolder&) = delete;

private:
    void Destroy() noexcept {
        if (inner_) {
            T inner = inner_;
            inner_ = T{};
            Deleter& deleter = this->GetDeleter();
            if constexpr (std::is_constructible_v<bool, const Deleter&>) {
                if (deleter) {
                    deleter(inner);
                }
            } else {
                deleter(inner);
            }
        }
    }

    T inner_;
};

}  // namespace aribcaption

#endif  // ARIBCAPTION_SCOPED_HOLDER_HPP
