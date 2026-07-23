// Core/status.h - internal engine status codes.
//
// NOT the ABI's cdi_status. Two different things, deliberately kept apart:
//
//   cdi_status (ABI)  - the small, FROZEN set the boundary exposes. Changing it is an
//                       ABI break affecting every deployed binary.
//   core::Status      - the engine's INTERNAL vocabulary. Free to grow forever.
//
// The Engine project maps Status -> cdi_status at the boundary. That mapping is the ONLY
// place the two meet. If they were one type, every internal error we ever wanted to add
// would be an ABI change - and we would stop adding them, which is how error reporting
// dies.
//
// ---------------------------------------------------------------------------
// AND NOTE THE OTHER DISTINCTION, which matters even more:
//
//   Status      = "THE OPERATION failed."           (out of memory, cancelled, bad arg)
//   Diagnostic  = "THE USER'S CODE has a problem."  (parse error, MISRA violation)
//
// A parse error is NOT a Status failure. Parsing SUCCEEDED - it successfully found
// problems, and reports them as Diagnostics. Conflating these is how a tool ends up
// unable to report 500 findings because it modelled findings as errors.
// ---------------------------------------------------------------------------

#pragma once

#include <cstdint>

namespace cdi::core {

enum class Status : std::int32_t {
    Ok = 0,

    // Programmer error - a bug on our side or the caller's.
    InvalidArgument,
    InvalidState,
    NotFound,
    AlreadyExists,
    OutOfRange,

    // Resource / environment.
    OutOfMemory,
    IoError,

    // Control flow.
    Cancelled,          // a CancellationToken was signalled - NOT an error, a decision
    Timeout,

    // Budgets. Reported HONESTLY: a truncated result must never masquerade as complete.
    // A silently-truncated call graph produces a silently-incomplete stub set, which
    // produces tests that pass for the wrong reason. The most dangerous failure is the
    // one that looks like success.
    DepthLimitExceeded,
    NodeBudgetExceeded,

    // Data.
    MalformedInput,     // e.g. invalid UTF-8
    Unsupported,        // a known-but-not-implemented case

    Internal,           // an invariant we believed was impossible
};

[[nodiscard]] constexpr bool is_ok(Status s) noexcept { return s == Status::Ok; }
[[nodiscard]] constexpr bool is_error(Status s) noexcept { return s != Status::Ok; }

// Stable, locale-invariant text. For logs and humans.
//
// Never localised: determinism (D1) forbids locale-dependent output from anything we
// hash, persist, or compare. Localisation happens at RENDER time, on the managed side.
[[nodiscard]] const char* to_string(Status s) noexcept;

}  // namespace cdi::core
