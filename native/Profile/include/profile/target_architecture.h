// profile/target_architecture.h - WHICH MACHINE the code is for (ADR-016 §3.2). Derived fact.
//
// PURPOSE
//   The nominal identity of the target machine. This exists because THE ABI UNDER-DETERMINES THE
//   ARCHITECTURE: `pointer_size == 8 && little-endian` is equally true of x86_64, aarch64 and
//   riscv64, so no function of scalar widths can recover "__x86_64__". The information was never in
//   ResolvedAbiModel - which is half of why the engine analysed a different program than GCC
//   compiled (FreeRTOS's `BaseType_t` is `long long` under __x86_64__ and `long` without it).
//
// DERIVED, NOT OWNED (C1 / ADR-015)
//   A profile does not HAVE an architecture - CompilerProfile::resolve_architecture(caps) DERIVES
//   one, exactly as resolve_abi(caps) derives an ABI. BuildCapabilities is the QUESTION; this is
//   the ANSWER. Never store one of these on a profile: profiles are process-wide, immutable and
//   shared across threads, and a stored copy would duplicate a fact that lives in caps.
//
// FACTS ONLY
//   This object contains NO macro names and NO spellings. "__x86_64__" / "_M_X64" / "__TRICORE__"
//   are one compiler's SPELLING of a fact recorded here; only CompilerProfile::render_environment()
//   may know a spelling (ADR-016 §4).
//
// NEVER FROM THE HOST (ADR-016 §7)
//   For FreeRTOS/MinGW the target arch happens to equal the host arch. That is a COINCIDENCE of
//   that corpus. Deriving a target fact from the host would pass FreeRTOS and silently corrupt
//   every cross-compilation target, including all of TASKING - and the corpus we test would not
//   catch it.
//
// DEPENDENCIES  profile/confidence.h, profile/build_capabilities.h. A leaf.

#pragma once

#include "profile/confidence.h"

#include <cstdint>
#include <string_view>

namespace cdi::profile {

// The nominal instruction-set family. A CLOSED enum on purpose (ADR-016 §16 Q2): an open string
// invites each profile to invent its own naming and re-creates duplicated knowledge one layer up.
enum class ArchFamily : std::uint8_t {
    Unknown = 0,   // not stated. NEVER guess a family to fill this in (ADR-016 Rule 6).
    X86_32,
    X86_64,
    Arm32,
    AArch64,
    TriCore,
    RiscV32,
    RiscV64,
    Avr,
};

[[nodiscard]] constexpr const char* to_string(ArchFamily f) noexcept {
    switch (f) {
        case ArchFamily::Unknown: return "unknown";
        case ArchFamily::X86_32:  return "x86-32";
        case ArchFamily::X86_64:  return "x86-64";
        case ArchFamily::Arm32:   return "arm32";
        case ArchFamily::AArch64: return "aarch64";
        case ArchFamily::TriCore: return "tricore";
        case ArchFamily::RiscV32: return "riscv32";
        case ArchFamily::RiscV64: return "riscv64";
        case ArchFamily::Avr:     return "avr";
    }
    return "?";
}

// Optional ISA features of the selected variant. Flags, because they are independent.
enum ArchOption : std::uint32_t {
    AO_None  = 0u,
    AO_Fpu   = 1u << 0,
    AO_Mpu   = 1u << 1,
    AO_Dsp   = 1u << 2,
    AO_Thumb = 1u << 3,
};

// The target machine. Immutable by construction; produced only by resolve_architecture().
class TargetArchitecture {
public:
    // Default: an honest "we do not know which machine". Emits no architecture macro.
    TargetArchitecture() = default;

    constexpr TargetArchitecture(ArchFamily family,
                                 std::string_view variant,
                                 std::uint32_t options,
                                 Confidence confidence) noexcept
        : family_(family), variant_(variant), options_(options), confidence_(confidence) {}

    [[nodiscard]] ArchFamily family() const noexcept { return family_; }

    // The core/sub-target within the family, e.g. "tc1.8", "cortex-m4f". FREE TEXT by design: the
    // family is a closed key, the variant is a label whose vocabulary is the target's own.
    [[nodiscard]] std::string_view variant() const noexcept { return variant_; }

    [[nodiscard]] std::uint32_t options() const noexcept { return options_; }
    [[nodiscard]] bool has_option(ArchOption o) const noexcept { return (options_ & o) != 0u; }

    // True when the family is stated. False means "unknown", which must render NOTHING rather than
    // a guessed architecture macro.
    [[nodiscard]] bool is_known() const noexcept { return family_ != ArchFamily::Unknown; }

    // ADR-013: every fact carries a confidence. Only a probe that ran a real compiler
    // (e.g. `gcc -dumpmachine`) may promote a fact to Verified.
    [[nodiscard]] Confidence confidence() const noexcept { return confidence_; }

private:
    ArchFamily       family_     = ArchFamily::Unknown;
    std::string_view variant_    = {};
    std::uint32_t    options_    = AO_None;
    Confidence       confidence_ = Confidence::Assumed;
};

}  // namespace cdi::profile
