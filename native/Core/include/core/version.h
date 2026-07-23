// Core - foundation library of the CanDoIt native engine.
//
// Core depends on NOTHING. That is a rule, not an accident.
//
// GOVERNANCE RULE (write it down, enforce it in review):
//     Nothing enters Core unless at least TWO other libraries need it.
// "Common" libraries become dumping grounds by default. This rule is the only thing
// that stops it, and it is the difference between a foundation and a junk drawer.
//
// Core will eventually own: arenas, EntityId, UTF-8 string views, Diagnostic (ADR-008),
// graph traversal (ADR-011), hashing, the result-buffer writer, determinism utilities.
// NONE of that is in scope for M0 - this milestone establishes the foundation, not the
// features.

#pragma once

#include <cstdint>

namespace cdi::core {

// Build identity of the engine core.
//
// Deliberately NOT derived from __DATE__ / __TIME__: determinism (invariant D1) forbids
// build timestamps from leaking into anything we emit. A binary must be reproducible.
struct Version {
    std::uint16_t major;
    std::uint16_t minor;
    std::uint16_t patch;
};

[[nodiscard]] Version version() noexcept;

// Stable, human-readable version string. Never localised, never timestamped.
[[nodiscard]] const char* version_string() noexcept;

}  // namespace cdi::core
