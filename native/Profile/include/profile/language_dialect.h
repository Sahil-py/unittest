// profile/language_dialect.h - WHICH LANGUAGE VARIANT is in force (ADR-016 §3.7). Derived fact.
//
// PURPOSE
//   ISO version and dialect are ORTHOGONAL AXES, and every compiler has both: `-std=c17` and
//   `-std=gnu17` are the SAME ISO version with DIFFERENT dialects, which is why GCC signals the
//   difference with a separate macro (__STRICT_ANSI__). A single ISO scalar cannot express
//   "C17 PLUS DSP-C 2000.01", which TASKING emits simultaneously. That is defect C3.
//
// SUBSUMES C2 - there is no CompilerFeatureSet
//   __STDC_NO_THREADS__ is not a separate "feature" concept; it is a NEGATIVE CONFORMANCE
//   STATEMENT about the language variant, and ISO C defines it in exactly those terms.
//   __STDC_HOSTED__, __STDC_NO_THREADS__ and __DSPC__ are one fact family: which variant of C,
//   with which optional parts, is in force. They must NOT live on CompilerIdentity: feature
//   availability depends on BuildCapabilities (--iso=c99 => atomics do not exist), while identity
//   is a leaf that is immutable per project. A compiler's identity cannot change because the user
//   passed a flag.
//
// DERIVED, NOT OWNED (ADR-015 pattern)
//   CompilerProfile::resolve_language(caps) DERIVES one. Never store it on a profile.
//
// FACTS ONLY
//   No macro names, no spellings. __STDC_VERSION__ / __DSPC__ / __STRICT_ANSI__ are one compiler's
//   SPELLING of a fact recorded here; only render_environment() may know a spelling.
//
// DEPENDENCIES  profile/confidence.h, profile/build_capabilities.h. A leaf.

#pragma once

#include "profile/build_capabilities.h"
#include "profile/confidence.h"

#include <cstdint>

namespace cdi::profile {

// The ISO version constant the standard itself mandates (C17 == 201710L). This is a FACT, not a
// spelling: every conforming compiler uses the same number; only the macro NAME differs.
// 0 means UNKNOWN - the user stated no standard and the profile documents no default.
inline constexpr std::uint32_t kIsoVersionUnknown = 0u;

[[nodiscard]] constexpr std::uint32_t iso_version_of(IsoCStandard s) noexcept {
    switch (s) {
        case IsoCStandard::C90: return 199409u;
        case IsoCStandard::C99: return 199901u;
        case IsoCStandard::C11: return 201112u;
        case IsoCStandard::C17: return 201710u;
        case IsoCStandard::C23: return 202311u;
        case IsoCStandard::Unspecified: break;
    }
    return kIsoVersionUnknown;
}

// Hosted vs freestanding. A TRI-STATE, deliberately, although ADR-016 §3.7 sketches it as a bool:
// TASKING documents "always 0" (freestanding) but StandardCProfile documents NOTHING, and a bool
// would force us to invent an answer for it. Rule 6 outranks the sketch (see the report).
enum class Hosting : std::uint8_t { Unknown = 0, Freestanding, Hosted };

// Dialect extensions in force. Flags: they are independent and can combine.
enum LangExtension : std::uint32_t {
    LE_None = 0u,
    LE_Gnu  = 1u << 0,   // GNU extensions (-std=gnuNN, TASKING --language=+gcc)
    LE_DspC = 1u << 1,   // DSP-C conformance (TASKING)
};

// Optional ISO facilities whose presence a compiler may declare.
enum LangFacility : std::uint32_t {
    LF_Threads = 1u << 0,   // <threads.h>     (__STDC_NO_THREADS__)
    LF_Atomics = 1u << 1,   // <stdatomic.h>   (__STDC_NO_ATOMICS__)
};

// Per-facility state. Unknown is a first-class answer: a facility we cannot honestly classify must
// render NOTHING rather than be reported as present (which a two-state model would silently do).
enum class FacilityState : std::uint8_t { Unknown = 0, Present, Absent };

// The language variant. Immutable by construction; produced only by resolve_language().
class LanguageDialect {
public:
    // Default: an honest "we know nothing" - unknown ISO version, unknown hosting, no extensions,
    // and EVERY facility Unknown (because `known_` is empty).
    LanguageDialect() = default;

    constexpr LanguageDialect(std::uint32_t iso_version,
                              Hosting hosting,
                              std::uint32_t extensions,
                              bool strict,
                              std::uint32_t known_facilities,
                              std::uint32_t absent_facilities,
                              Confidence confidence) noexcept
        : iso_version_(iso_version), extensions_(extensions),
          known_facilities_(known_facilities), absent_facilities_(absent_facilities),
          hosting_(hosting), strict_(strict), confidence_(confidence) {}

    // The ISO constant (201710 for C17), or kIsoVersionUnknown. Renders nothing when unknown.
    [[nodiscard]] std::uint32_t iso_version() const noexcept { return iso_version_; }
    [[nodiscard]] bool iso_version_is_known() const noexcept {
        return iso_version_ != kIsoVersionUnknown;
    }

    [[nodiscard]] Hosting hosting() const noexcept { return hosting_; }

    [[nodiscard]] std::uint32_t extensions() const noexcept { return extensions_; }
    [[nodiscard]] bool has_extension(LangExtension e) const noexcept {
        return (extensions_ & e) != 0u;
    }

    // Strict ISO conformance was requested (TASKING --language, GCC -std=cNN rather than gnuNN).
    // Renders __STDC__ 1 / __STRICT_ANSI__ - which ADR-016 §5 lists as a dialect rendering, which
    // is why the fact belongs here.
    [[nodiscard]] bool strict() const noexcept { return strict_; }

    // Tri-state. A facility we never classified stays Unknown - never silently "Present".
    [[nodiscard]] FacilityState facility(LangFacility f) const noexcept {
        if ((known_facilities_ & f) == 0u) return FacilityState::Unknown;
        return (absent_facilities_ & f) != 0u ? FacilityState::Absent : FacilityState::Present;
    }

    [[nodiscard]] Confidence confidence() const noexcept { return confidence_; }

private:
    std::uint32_t iso_version_       = kIsoVersionUnknown;
    std::uint32_t extensions_        = LE_None;
    std::uint32_t known_facilities_  = 0u;   // facilities whose state we can state at all
    std::uint32_t absent_facilities_ = 0u;   // of those, the ones declared ABSENT
    Hosting       hosting_           = Hosting::Unknown;
    bool          strict_            = false;
    Confidence    confidence_        = Confidence::Assumed;
};

}  // namespace cdi::profile
