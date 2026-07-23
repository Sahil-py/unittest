// Core/cancellation.h - cooperative cancellation.
//
// WHY THIS EXISTS
//
// Parsing a large project can take seconds. A user who clicks "Cancel", closes a form,
// or edits a file mid-parse must not wait for the whole thing to finish - and the engine
// must not be killed mid-write, leaving a half-published revision.
//
// So: COOPERATIVE cancellation. Long loops poll a token and return Status::Cancelled.
// There is no thread-killing, no exception injection, no forcible unwind - all of which
// are ways to corrupt state and are why std::thread has no cancel().
//
//
// CANCELLED IS NOT AN ERROR
//
// Status::Cancelled means "we were asked to stop", not "something went wrong". Callers
// must distinguish: a cancelled parse should leave NO diagnostics complaining about
// incomplete input, and must not mark the translation unit as failed. Reporting
// cancellation as failure is how a UI ends up showing 400 phantom errors every time
// somebody types.
//
//
// COST
//
// is_cancelled() is a single relaxed atomic load - a few nanoseconds, no fence, no
// contention. Cheap enough to poll per statement in the parser, which is what makes
// cancellation responsive rather than theoretical. It must be, or nobody will call it.

#pragma once

#include <atomic>
#include <memory>

namespace cdi::core {

namespace detail {
struct CancellationState {
    std::atomic<bool> cancelled{false};
};
}  // namespace detail

// The read side. Copyable, cheap, thread-safe. Hand this to workers.
//
// A default-constructed token is NEVER cancelled, so code that does not care about
// cancellation can simply take a default-constructed one and ignore the whole subject.
class CancellationToken {
public:
    CancellationToken() noexcept = default;

    explicit CancellationToken(std::shared_ptr<detail::CancellationState> state) noexcept
        : state_(std::move(state)) {}

    // memory_order_relaxed is correct here, and the reasoning matters:
    //
    // We do not need this load to synchronise any other memory. It answers exactly one
    // question - "has someone asked us to stop?" - and a slightly stale `false` is
    // harmless: we simply check again a few microseconds later.
    //
    // Using seq_cst would put a full fence in the parser's innermost loop for no benefit
    // whatsoever. That is the difference between cancellation being free and cancellation
    // being something people strip out of hot loops "for performance".
    [[nodiscard]] bool is_cancelled() const noexcept {
        return state_ && state_->cancelled.load(std::memory_order_relaxed);
    }

    // True if this token can never be cancelled (the default-constructed case).
    [[nodiscard]] bool can_be_cancelled() const noexcept { return state_ != nullptr; }

private:
    std::shared_ptr<detail::CancellationState> state_;
};

// The write side. Held by whoever owns the operation (the ABI layer, the UI).
//
// Deliberately non-copyable: exactly one owner may cancel. Two owners means two places
// that think they control the lifetime, and that is how "who cancelled this?" becomes
// unanswerable.
class CancellationSource {
public:
    CancellationSource()
        : state_(std::make_shared<detail::CancellationState>()) {}

    CancellationSource(const CancellationSource&)            = delete;
    CancellationSource& operator=(const CancellationSource&) = delete;
    CancellationSource(CancellationSource&&) noexcept        = default;
    CancellationSource& operator=(CancellationSource&&) noexcept = default;

    // Idempotent, and safe to call from any thread.
    //
    // Release ordering: everything this thread wrote before cancelling must be visible
    // to a worker that observes the cancellation. (Relaxed on the read side is still
    // correct - workers only ever read the flag itself, never data published with it.)
    void cancel() noexcept {
        if (state_) {
            state_->cancelled.store(true, std::memory_order_release);
        }
    }

    [[nodiscard]] bool is_cancelled() const noexcept {
        return state_ && state_->cancelled.load(std::memory_order_relaxed);
    }

    [[nodiscard]] CancellationToken token() const noexcept {
        return CancellationToken{state_};
    }

private:
    std::shared_ptr<detail::CancellationState> state_;
};

}  // namespace cdi::core
