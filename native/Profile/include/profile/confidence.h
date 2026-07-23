// profile/confidence.h - epistemic status of a compiler fact. (ADR-013 / A-02, KB-02)
//
// PURPOSE
//   Distinguish what we KNOW from what we GUESSED. A layout rule may be used at any
//   confidence, but a guess must never be indistinguishable from ground truth.
//
// RESPONSIBILITY
//   A three-level scale, and the rule that they never render alike.
//
// DEPENDENCIES  Core only.
// THREAD SAFETY  A plain enum. Trivially shareable.
// COMPLEXITY  O(1).
//
// WHY THIS EXISTS
//   The KB was transcribed from a MANUAL, and manuals are incomplete and sometimes wrong
//   (a real defect, KB-01, shipped in v1.1). ADR-013: the COMPILER is the source of truth
//   for the KB; documentation is supporting evidence. This enum makes that operative: an
//   'assumed' rule is used, but always visibly labelled, until a compiler verifies it.

#pragma once

#include <cstdint>

namespace cdi::profile {

enum class Confidence : std::uint8_t {
    // We guessed. Reasonable inference; nobody checked. Treat as suspect.
    // This is the SAFE DEFAULT: a wrongly-labelled 'assumed' is harmless; a wrongly-
    // labelled 'verified' is a lie the whole system will believe.
    Assumed = 0,

    // The manual says so. Probably right. NOT proven - manuals lag implementations.
    Documented = 1,

    // The compiler was asked (DWARF / probe) and answered. Ground truth.
    Verified = 2,
};

// The weakest of two confidences. Used to combine premises: a conclusion is only as
// certain as its least-certain input.
[[nodiscard]] constexpr Confidence weakest(Confidence a, Confidence b) noexcept {
    return (static_cast<std::uint8_t>(a) < static_cast<std::uint8_t>(b)) ? a : b;
}

[[nodiscard]] constexpr const char* to_string(Confidence c) noexcept {
    switch (c) {
        case Confidence::Assumed:    return "assumed";
        case Confidence::Documented: return "documented";
        case Confidence::Verified:   return "verified";
    }
    return "assumed";  // unknown -> the safe default, never 'verified'
}

}  // namespace cdi::profile
