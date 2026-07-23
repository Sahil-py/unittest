// profile/compiler_identity.h - WHICH compiler, WHICH version (ADR-016 §3.1). Immutable fact.
//
// PURPOSE
//   Names and versions the compiler as a FACT, compiler-neutrally. This is the one fact in the
//   compiler environment that is CONFIGURED (or probed) rather than derived: a version number is
//   not computable from anything else we model. `CompilerProfile::id()` is an opaque string, so
//   before this type existed `__GNUC__ = 16` was underivable - which is half of why the engine
//   analysed a different program than GCC compiled (see COMPILERPROFILE_EQUIVALENCE_REPORT.md).
//
// WHAT THIS IS NOT (ADR-016, deliberately)
//   - It does NOT render macros. A macro is a compiler's SPELLING of a fact; only
//     CompilerProfile::render_environment() may know a spelling.
//   - It does NOT carry a feature set. Feature availability depends on BuildCapabilities
//     (--iso=c99 means atomics do not exist), and this type must stay a leaf that is immutable per
//     project. A compiler's identity cannot change because the user passed a flag. Feature-test
//     macros (__STDC_NO_THREADS__ ...) are renderings of LanguageDialect, never of identity.
//   - It knows nothing about architecture, the host, or the ABI.
//
// DEPENDENCIES  profile/confidence.h only. A leaf: no dependencies on anything derived.
//
// LIFETIME  Immutable for a project; outlives any single analysis. Profiles are process-wide and
//           shared across threads, so every accessor is const and noexcept.

#pragma once

#include "profile/confidence.h"

#include <cstdint>
#include <string_view>

namespace cdi::profile {

// Who makes the compiler. A CLOSED enum on purpose: an open string invites each profile to invent
// its own naming and re-creates duplicated knowledge one layer up (ADR-016 §16 Q2).
enum class CompilerVendor : std::uint8_t {
    Unknown = 0,   // not a real compiler, or not stated. NEVER guess a vendor to fill this in.
    Gnu,           // gcc
    Llvm,          // clang, armclang
    Microsoft,     // cl.exe
    Tasking,       // ctc / cctc
    Iar,           // iccarm ...
    GreenHills,    // ccarm ...
};

// A compiler version. `build` exists because MSVC's _MSC_FULL_VER needs a 4th component that a
// major/minor/patch triple cannot express (review finding N2).
//
// UNKNOWN IS REPRESENTED BY major == 0. No real compiler is version 0, and "unknown is preferable
// to guessed" (ADR-016 Rule 6): a profile that does not know its version must say so rather than
// invent one, because a wrong __GNUC__ selects the wrong #if branch just as silently as a missing
// one does.
struct CompilerVersion {
    std::uint32_t major = 0;
    std::uint32_t minor = 0;
    std::uint32_t patch = 0;
    std::uint32_t build = 0;

    [[nodiscard]] bool is_known() const noexcept { return major != 0; }
};

// The compiler's identity. Immutable by construction: constructed once, then read-only.
class CompilerIdentity {
public:
    // Default: an honest "we do not know". Used by a profile that models no real compiler.
    CompilerIdentity() = default;

    constexpr CompilerIdentity(CompilerVendor vendor,
                               std::string_view product,
                               CompilerVersion version,
                               std::string_view version_text,
                               Confidence confidence) noexcept
        : vendor_(vendor), product_(product), version_(version),
          version_text_(version_text), confidence_(confidence) {}

    [[nodiscard]] CompilerVendor vendor() const noexcept { return vendor_; }

    // Toolchain product name, e.g. "gcc", "VX-toolset". Free text: it is a label, not a key.
    [[nodiscard]] std::string_view product() const noexcept { return product_; }

    [[nodiscard]] const CompilerVersion& version() const noexcept { return version_; }

    // Display/provenance text, e.g. "16.1.0", "6.3r1". Empty when the version is unknown.
    [[nodiscard]] std::string_view version_text() const noexcept { return version_text_; }

    // ADR-013: every fact carries a confidence. Documented facts come from a vendor manual;
    // only a probe that ran a real compiler may promote a fact to Verified.
    [[nodiscard]] Confidence confidence() const noexcept { return confidence_; }

private:
    CompilerVendor   vendor_       = CompilerVendor::Unknown;
    std::string_view product_      = {};
    CompilerVersion  version_      = {};
    std::string_view version_text_ = {};
    Confidence       confidence_   = Confidence::Assumed;
};

}  // namespace cdi::profile
