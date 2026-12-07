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

template <class T, class Deleter, bool UseEBO = std::is_empty_v<Deleter> && !std::is_final_v<Deleter>>
class CompressedHolder {
public:
    CompressedHolder() noexcept(std::is_nothrow_default_constructible_v<Deleter>) : inner_{}, deleter_{} {}
    explicit CompressedHolder(T inner) noexcept(std::is_nothrow_default_constructible_v<Deleter>)
        : inner_(inner), deleter_{} {}
    CompressedHolder(T inner, Deleter deleter) noexcept(std::is_nothrow_move_constructible_v<Deleter>)
        : inner_(inner), deleter_(std::move(deleter)) {}

    T& GetInner() noexcept { return inner_; }
    const T& GetInner() const noexcept { return inner_; }
    Deleter& GetDeleter() noexcept { return deleter_; }
    const Deleter& GetDeleter() const noexcept { return deleter_; }

private:
    T inner_;
    Deleter deleter_;
};

template <class T, class Deleter>
class CompressedHolder<T, Deleter, true> : private Deleter {
public:
    CompressedHolder() noexcept(std::is_nothrow_default_constructible_v<Deleter>) : Deleter{}, inner_{} {}
    explicit CompressedHolder(T inner) noexcept(std::is_nothrow_default_constructible_v<Deleter>)
        : Deleter{}, inner_(inner) {}
    CompressedHolder(T inner, Deleter deleter) noexcept(std::is_nothrow_move_constructible_v<Deleter>)
        : Deleter(std::move(deleter)), inner_(inner) {}

    T& GetInner() noexcept { return inner_; }
    const T& GetInner() const noexcept { return inner_; }
    Deleter& GetDeleter() noexcept { return *this; }
    const Deleter& GetDeleter() const noexcept { return *this; }

private:
    T inner_;
};

}  // namespace internal

template <class T, class Deleter = void (*)(T)>
class ScopedHolder {
    static_assert(std::is_invocable_v<Deleter&, T>, "ScopedHolder Deleter must be invocable with T");

public:
    ScopedHolder() noexcept(std::is_nothrow_default_constructible_v<Deleter>) : storage_() {}

    template <class D = Deleter,
              std::enable_if_t<std::is_default_constructible_v<D> && !std::is_pointer_v<D>, int> = 0>
    explicit ScopedHolder(T inner) noexcept(std::is_nothrow_default_constructible_v<Deleter>)
        : storage_(inner) {}

    ScopedHolder(T inner, Deleter deleter) noexcept(std::is_nothrow_move_constructible_v<Deleter>)
        : storage_(inner, std::move(deleter)) {}

    // Allow move construct
    ScopedHolder(ScopedHolder&& holder) noexcept(std::is_nothrow_move_constructible_v<Deleter>)
        : storage_(holder.storage_.GetInner(), std::move(holder.storage_.GetDeleter())) {
        holder.storage_.GetInner() = T{};
        if constexpr (std::is_pointer_v<Deleter>) {
            holder.storage_.GetDeleter() = nullptr;
        }
    }

    ~ScopedHolder() noexcept {
        Destroy();
    }

    [[nodiscard]]
    T Get() const noexcept {
        return storage_.GetInner();
    }

    operator T() const noexcept {
        return storage_.GetInner();
    }

    T operator->() const noexcept {
        return storage_.GetInner();
    }

    [[nodiscard]]
    T* GetAddressOf() noexcept {
        return std::addressof(storage_.GetInner());
    }

    [[nodiscard]]
    T* ReleaseAndGetAddressOf() noexcept {
        Destroy();
        return std::addressof(storage_.GetInner());
    }

    [[nodiscard]]
    T Take() noexcept {
        T& inner_ref = storage_.GetInner();
        T inner = inner_ref;
        inner_ref = T{};
        return inner;
    }

    void Reset(T new_inner = T{}) noexcept {
        if (storage_.GetInner() != new_inner) {
            Destroy();
            storage_.GetInner() = new_inner;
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
        storage_.GetInner() = rhs.storage_.GetInner();
        storage_.GetDeleter() = std::move(rhs.storage_.GetDeleter());
        rhs.storage_.GetInner() = T{};
        if constexpr (std::is_pointer_v<Deleter>) {
            rhs.storage_.GetDeleter() = nullptr;
        }
        return *this;
    }

public:
    // Disallow copy and assign
    ScopedHolder(const ScopedHolder&) = delete;
    ScopedHolder& operator=(const ScopedHolder&) = delete;

private:
    void Destroy() noexcept {
        T& inner_ref = storage_.GetInner();
        if (inner_ref) {
            T inner = inner_ref;
            inner_ref = T{};
            Deleter& deleter = storage_.GetDeleter();
            if constexpr (!std::is_empty_v<Deleter> && std::is_constructible_v<bool, const Deleter&>) {
                if (deleter) {
                    deleter(inner);
                }
            } else {
                deleter(inner);
            }
        }
    }

    internal::CompressedHolder<T, Deleter> storage_;
};

}  // namespace aribcaption

#endif  // ARIBCAPTION_SCOPED_HOLDER_HPP
