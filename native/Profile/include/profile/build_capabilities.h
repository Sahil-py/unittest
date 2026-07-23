// profile/build_capabilities.h - the user's neutral build configuration.
//
// PURPOSE
//   Carry the options the CUSTOMER SELECTED, as NEUTRAL data - never as raw flag strings, never
//   as a compiler-name branch.
//
// RESPONSIBILITY
//   THE INPUT to every CompilerProfile::resolve_* (ADR-015 / ADR-016 Rev 3 §3.4):
//
//       BuildCapabilities  --resolve_abi()----------->  ResolvedAbiModel
//        (THE QUESTION)    --resolve_architecture()-->  TargetArchitecture
//                          --resolve_language()------>  LanguageDialect
//
//   CHARTER WIDENED (ADR-016 Rev 3 §3.4.1). This type used to be scoped to "ABI-affecting
//   options". That was correct while resolve_abi() was the only resolver - and resolve_abi()
//   genuinely does not consult the core or the language. But ADR-016 makes this the input to
//   THREE resolvers, and the type's own NAME already says "Build", not "Abi". The narrow charter
//   is why --iso had no home, which is why resolve_language() could not be written honestly.
//
// OWNERSHIP - THE QUESTION, NEVER THE ANSWER
//   This holds what the user SELECTED. Every derived fact (ABI, architecture, dialect) is an
//   ANSWER computed from it and lives in its own immutable value.
//     * NEVER store an answer here.
//     * NEVER store the question in a derived fact - that was defect C1 (the same fact in two
//       places, with nothing to reconcile them when they disagree).
//   "the user selected --iso=99" and "the ISO version is 199901L" are DIFFERENT facts with
//   different owners. That is why this is not duplication.
//
// DEPENDENCIES  Core only.
// THREAD SAFETY  Immutable value type. Shareable.
// COMPLEXITY  O(1).
//
// DEPENDENCIES  Core only.
// THREAD SAFETY  Immutable value type. Shareable.
// COMPLEXITY  O(1).
//
// WHY NEUTRAL (ADR-001)
//   The engine must never see "--uchar". It sees BuildCapabilities.char_unsigned. Each
//   profile maps its own flags onto these neutral fields; the layout engine consumes the
//   neutral fields. That is what keeps the engine compiler-independent while still being
//   correct under non-default options (KB-04).

#pragma once

#include <cstdint>

namespace cdi::profile {

// The optimisation/size tradeoff, which affects TASKING word-packing.
// Neutral scale 0..4 (0 = size, 4 = speed), mirroring TASKING --tradeoff but named neutrally.
enum class Tradeoff : std::uint8_t { T0 = 0, T1, T2, T3, T4, Default = T4 };

// Which ISO C standard the user selected. Neutral: this is the STANDARD, not a flag spelling.
// Each profile maps its own switch onto it (TASKING --iso=99, GCC -std=c99, MSVC /std:c11).
//
// Unspecified means EXACTLY "the user did not state one" - NOT "C17". It is the difference
// between a question left blank and an answer invented for it: on Unspecified a profile applies
// its own DOCUMENTED default (TASKING: C17), while a profile that documents no default must
// yield Unknown and render nothing (ADR-016 Rule 6: unknown is preferable to guessed).
enum class IsoCStandard : std::uint8_t { Unspecified = 0, C90, C99, C11, C17, C23 };

struct BuildCapabilities {
    // --uchar  : char becomes unsigned.
    bool char_unsigned = false;

    // --signed-bitfields : plain int bit-fields become signed.
    bool signed_bitfields = false;

    // --integer-enumeration : every enum becomes 32-bit (default: smallest suitable).
    bool integer_enumeration = false;

    // --tradeoff : affects whether structs are word-packed for LD.D/ST.D.
    Tradeoff tradeoff = Tradeoff::Default;

    // --- Language selection (ADR-016 Rev 3 §3.4.2). Input to resolve_language(). ---
    //
    // NOT YET CONSUMED: LanguageDialect and resolve_language() are T3. These fields exist so that
    // T3 can be written honestly - without them resolve_language(caps) would be a function of caps
    // that never reads caps, and would have to return a guessed C17 (ADR-016 Rev 3 §3.4.1).

    // --iso=90|99|11|17 / -std=c99 / /std:c11 : which ISO C standard.
    // Unspecified => the profile's DOCUMENTED default applies; it does NOT mean C17.
    IsoCStandard iso = IsoCStandard::Unspecified;

    // TASKING --language (strict) / GCC -std=cNN (vs gnuNN) : strict ISO conformance.
    // The compiler asserts full ISO conformance; TASKING renders __STDC__ 1 rather than 0.
    bool strict_iso = false;

    // TASKING --language=+gcc (-Ag) / GCC -std=gnuNN : GNU extensions enabled.
    // A DIALECT axis, orthogonal to `iso`: -std=c17 and -std=gnu17 are the SAME ISO version with
    // different dialects, which is why one ISO scalar could never express this (ADR-016 §3.7 / C3).
    bool gnu_extensions = false;

    // The default option set: "the user stated nothing". Every field is a neutral zero/Unspecified,
    // so each profile applies its own documented defaults. This is the input behind default_abi().
    [[nodiscard]] static constexpr BuildCapabilities defaults() noexcept {
        return BuildCapabilities{};
    }

    friend constexpr bool operator==(const BuildCapabilities&, const BuildCapabilities&) = default;
};

}  // namespace cdi::profile
