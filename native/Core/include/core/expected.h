// Core/expected.h - explicit error propagation without exceptions.
//
// WHY NOT JUST USE EXCEPTIONS INTERNALLY?
//
// Exceptions are allowed inside the DLL (only the ABI forbids them crossing). But we
// choose not to use them for control flow, for three reasons:
//
//   1. The hot path. The frontend targets >10 MB/s/core. Exception handling costs
//      nothing when not thrown - but it constrains optimisation and inlining, and it
//      makes the cost of an error path invisible in the code.
//   2. Error paths must be VISIBLE. A function returning Result<T> declares in its type
//      that it can fail. A function that throws does not. Over ten years, invisible
//      failure modes are how a codebase stops being trustworthy.
//   3. Every ABI export is already wrapped in catch(...). Using exceptions internally
//      means our own errors and genuine catastrophes look identical at the boundary.
//
// WHY NOT std::expected?  It is C++23. We are on C++20. This is the same shape, minus
// the parts we do not need. When we move to C++23 this becomes a typedef.

#pragma once

#include "core/status.h"

#include <cassert>
#include <new>
#include <type_traits>
#include <utility>

namespace cdi::core {

// A value, or an error. Never both. Never neither.
template <typename T, typename E = Status>
class Expected {
    static_assert(!std::is_same_v<T, E>, "Expected<T,E> requires distinct T and E");

public:
    // Deliberately NOT explicit: `return value;` and `return Status::OutOfMemory;`
    // should both just work. Ceremony at every return site is how people stop
    // propagating errors properly.
    Expected(T value) noexcept(std::is_nothrow_move_constructible_v<T>)
        : has_value_(true) {
        new (&storage_.value) T(std::move(value));
    }

    Expected(E error) noexcept(std::is_nothrow_move_constructible_v<E>)
        : has_value_(false) {
        new (&storage_.error) E(std::move(error));
    }

    Expected(const Expected& other) : has_value_(other.has_value_) {
        if (has_value_) new (&storage_.value) T(other.storage_.value);
        else            new (&storage_.error) E(other.storage_.error);
    }

    Expected(Expected&& other) noexcept : has_value_(other.has_value_) {
        if (has_value_) new (&storage_.value) T(std::move(other.storage_.value));
        else            new (&storage_.error) E(std::move(other.storage_.error));
    }

    Expected& operator=(Expected other) noexcept {
        swap(other);
        return *this;
    }

    ~Expected() { destroy(); }

    void swap(Expected& other) noexcept {
        Expected tmp(std::move(other));
        other.destroy();
        other.construct_from(std::move(*this));
        destroy();
        construct_from(std::move(tmp));
    }

    [[nodiscard]] bool has_value() const noexcept { return has_value_; }
    explicit operator bool() const noexcept { return has_value_; }

    // Precondition: has_value(). Asserted in debug.
    //
    // We deliberately do NOT throw on a bad access. Throwing here would reintroduce the
    // exception dependency this type exists to remove, and would turn a programmer bug
    // into a runtime surprise. A debug assert fails loudly, at the bug.
    [[nodiscard]] T& value() & noexcept {
        assert(has_value_ && "Expected::value() on an error");
        return storage_.value;
    }
    [[nodiscard]] const T& value() const& noexcept {
        assert(has_value_ && "Expected::value() on an error");
        return storage_.value;
    }
    [[nodiscard]] T&& value() && noexcept {
        assert(has_value_ && "Expected::value() on an error");
        return std::move(storage_.value);
    }

    [[nodiscard]] const E& error() const& noexcept {
        assert(!has_value_ && "Expected::error() on a value");
        return storage_.error;
    }

    // The safe accessor. Use this when a default is genuinely acceptable - and think
    // twice, because "a default is acceptable" is often how errors get swallowed.
    template <typename U>
    [[nodiscard]] T value_or(U&& fallback) const& {
        return has_value_ ? storage_.value : static_cast<T>(std::forward<U>(fallback));
    }

private:
    void destroy() noexcept {
        if (has_value_) storage_.value.~T();
        else            storage_.error.~E();
    }

    void construct_from(Expected&& other) noexcept {
        has_value_ = other.has_value_;
        if (has_value_) new (&storage_.value) T(std::move(other.storage_.value));
        else            new (&storage_.error) E(std::move(other.storage_.error));
    }

    union Storage {
        Storage() {}
        ~Storage() {}
        T value;
        E error;
    } storage_;

    bool has_value_;
};

// The common case: a value, or a Status.
template <typename T>
using Result = Expected<T, Status>;

// For operations that produce no value but can fail.
//
// Named VoidResult rather than Result<void>: specialising Expected for void doubles the
// code for one case that a plain Status already models perfectly. Simplicity wins.
using VoidResult = Status;

// TRY(expr) - propagate an error, or bind the value.
//
// Rationale for a macro: without it, every call site needs four lines of boilerplate,
// and the fourth line is the one people forget. C++20 has no better mechanism (no
// coroutine-free `?` operator). We accept one macro to make error propagation the path
// of least resistance - because an error-handling scheme that is tedious is an
// error-handling scheme that gets skipped.
//
// Uses the GNU/MSVC statement-expression-free form: assign, check, continue.
#define CDI_TRY_ASSIGN(var, expr)                     \
    auto&& cdi_tmp_##__LINE__ = (expr);               \
    if (!cdi_tmp_##__LINE__) {                        \
        return cdi_tmp_##__LINE__.error();            \
    }                                                 \
    var = std::move(cdi_tmp_##__LINE__).value()

#define CDI_TRY_STATUS(expr)                          \
    do {                                              \
        const ::cdi::core::Status cdi_s_ = (expr);    \
        if (::cdi::core::is_error(cdi_s_)) {          \
            return cdi_s_;                            \
        }                                             \
    } while (0)

}  // namespace cdi::core
