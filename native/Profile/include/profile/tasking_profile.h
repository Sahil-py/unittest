// profile/tasking_profile.h - the TASKING VX-toolset TriCore profile.
//
// PURPOSE
//   Model the TASKING TriCore ABI and layout rules, as defined by Architecture v1.2's
//   Knowledge Base (data_types.json + layout_rules.json, KB v1.2).
//
// RESPONSIBILITY
//   Serve TASKING facts; resolve the TASKING ABI (option-aware); select TriCoreRecordLayout.
//
// DEPENDENCIES  Core, profile/*. No Frontend/Model. No process, no flags (ADR-001).
//
// THREAD SAFETY
//   Immutable after construction. Safe to share.
//
// COMPLEXITY  resolve_abi O(1); lookups O(n) over small tables.
//
// ============================================================================
// CONFIDENCE (ADR-013 / A-02) - the honest core of this profile
//
//   Every fact here carries a Confidence. The scalar sizes/alignments are DOCUMENTED
//   (the manual states them). The bit-field ORDER, STRADDLING, and ZERO-WIDTH rules, and
//   the halfword/word-packing EDGE cases, are ASSUMED - MISSING_INFORMATION.md 3/5 says
//   the manual does not specify them.
//
//   These are the "Pending Compiler Verification" facts. They are IMPLEMENTED (we must
//   ship a working layout) but LABELLED, and they stay Assumed until a real ctc.exe (via
//   the validation backend) promotes them to Verified. tricore-elf-gcc CANNOT promote them
//   - it uses a different ABI (natural alignment), so it is the wrong reference for TASKING.
// ============================================================================
//
// THE NON-NATURAL ALIGNMENT WARNING
//   TASKING alignment is NOT natural: int size 4 / ALIGN 2; double size 8 / ALIGN 4;
//   long long size 8 / align 4. A layout engine assuming align==size is wrong on nearly
//   every TASKING struct. This is the single most likely silent layout bug in the project.

#pragma once

#include "profile/compiler_profile.h"

#include <string>
#include <vector>

namespace cdi::profile {

class TASKINGProfile final : public CompilerProfile {
public:
    TASKINGProfile();

    [[nodiscard]] std::string_view id() const noexcept override { return "tasking/tc1.8"; }

    // ADR-016 §3.1. Vendor and product are Documented (TASKING manuals / the reverse-engineered KB).
    //
    // The VERSION IS DELIBERATELY UNKNOWN. `id()` says "tc1.8", but that is the TriCore CORE, not
    // the compiler release - nothing in this profile or its KB states which ctc version we model.
    // The KB documents only the FORMAT of __VERSION__ ("6.3r1 => 6003"), by example, which is not a
    // statement that we model 6.3r1. Stating a version we do not know would render a __VERSION__ /
    // __REVISION__ that is guessed, and a wrong version selects the wrong #if branch exactly as
    // silently as a missing one (ADR-016 Rule 6). A licensed ctc probe, or explicit configuration,
    // is the legitimate way to fill this in - never inference.
    [[nodiscard]] const CompilerIdentity& identity() const noexcept override {
        static const CompilerIdentity kIdentity{
            CompilerVendor::Tasking, "VX-toolset", CompilerVersion{}, "", Confidence::Documented};
        return kIdentity;
    }

    // ADR-016 §3.2 / C1. DERIVED, not stored: `caps` is the question, this is the answer.
    //
    // Family TriCore and core "tc1.8" are DOCUMENTED, not guessed: compiler_profile.json records
    // `"defaultCore": "tc1.8"` / `"coreMacro": "__CORE_TC18__"`, and compiler_flags.json states the
    // --core default is tc1.8. This profile is the tc1.8 profile - its own id() says so.
    //
    // TWO FACTS ARE DELIBERATELY NOT STATED, because our KB does not contain them:
    //
    //   * The core cannot yet be OVERRIDDEN. The KB says "the TriCore toolset derives the core from
    //     the processor you selected (--cpu)" but never publishes that table, and BuildCapabilities
    //     carries no target selector at all. So `--cpu=tc33x => core?` is UNKNOWABLE from what we
    //     model. Inventing the mapping would render a __CORE_xx__ we cannot justify, and a wrong
    //     core selects the wrong #if branch exactly as silently as a missing one (ADR-016 Rule 6).
    //
    //   * FPU is left unset. __FPU__ is "defined when an FPU is present FOR THE SELECTED CORE (i.e.
    //     --fp-model=+soft NOT used)" - so it depends on a core->FPU table we do not have AND on
    //     --fp-model, which BuildCapabilities does not carry. AO_None here means "not stated", not
    //     "no FPU"; nothing renders __FPU__ yet, so nothing is misreported.
    //
    // Both gaps are inputs we lack, not decisions we deferred. They are reported, not worked around.
    [[nodiscard]] TargetArchitecture resolve_architecture(
        const BuildCapabilities& /*caps*/) const override {
        return TargetArchitecture{ArchFamily::TriCore, "tc1.8", AO_None, Confidence::Documented};
    }

    // ADR-016 §3.7. Every value below is DOCUMENTED in the KB - none is inferred:
    //
    //   * iso_version : predefined_macros.json - "__STDC_VERSION__ ... Follows --iso. Default C17";
    //     compiler_profile.json - "defaultCStandard": "C17". So `--iso` is honoured when stated,
    //     and Unspecified falls back to this profile's OWN documented default (C17). That is a
    //     documented default, not a guess - the same standing as tc1.8 in resolve_architecture.
    //   * hosting     : "__STDC_HOSTED__ ... Always 0 (freestanding, not hosted)".
    //   * DSP-C       : "__DSPC__ ... Indicates conformance to the DSP-C standard. Expands to 1" -
    //     unconditional for this toolset. Its version (200001L) is a CONSTANT OF DSP-C that this
    //     profile knows; the FACT is that DSP-C is in force, so it needs no field here.
    //   * GNU         : KB gccCompatibilityMacros - "enabledBy: --language=+gcc (-Ag)".
    //   * Threads     : "__STDC_NO_THREADS__ ... Expands to 1: <threads.h> is NOT supported."
    //
    // ATOMICS IS DELIBERATELY LEFT UNKNOWN (not in the known_ mask). The KB entry contradicts
    // itself: it records value "0" with meaning "atomics ARE supported", yet its own example is
    // `#if !defined(__STDC_NO_ATOMICS__)` - and a macro DEFINED to 0 makes that false, i.e. "no
    // atomics", the opposite of the stated meaning. ISO C defines this macro to be present ONLY
    // when atomics are absent, and GCC accordingly emits it not at all. Either TASKING has a
    // vendor quirk or our KB recorded "not defined" as "defined to 0"; ctc is licence-gated and
    // cannot arbitrate. Disputed => Unknown (task rule; ADR-016 Rule 6).
    [[nodiscard]] LanguageDialect resolve_language(const BuildCapabilities& caps) const override {
        const std::uint32_t iso = caps.iso == IsoCStandard::Unspecified
                                      ? iso_version_of(IsoCStandard::C17)   // documented default
                                      : iso_version_of(caps.iso);
        return LanguageDialect{
            iso,
            Hosting::Freestanding,                               // documented: always 0
            LE_DspC | (caps.gnu_extensions ? LE_Gnu : LE_None),
            caps.strict_iso,
            LF_Threads,                                          // known: threads only
            LF_Threads,                                          // absent: threads
            Confidence::Documented};
    }
    [[nodiscard]] std::string_view display_name() const noexcept override {
        return "TASKING VX-toolset TriCore (tc1.8)";
    }

    [[nodiscard]] ResolvedAbiModel resolve_abi(const BuildCapabilities& caps) const override;

    [[nodiscard]] const LayoutRules& layout_rules() const noexcept override { return rules_; }
    [[nodiscard]] LayoutStrategyId layout_strategy_id() const noexcept override {
        return LayoutStrategyId::TriCoreRecordLayout;
    }

    [[nodiscard]] const KeywordInfo*   find_keyword(std::string_view) const noexcept override;
    [[nodiscard]] const TypeInfo*      find_type(std::string_view) const noexcept override;
    [[nodiscard]] const AttributeInfo* find_attribute(std::string_view) const noexcept override;
    [[nodiscard]] const IntrinsicInfo* find_intrinsic(std::string_view) const noexcept override;
    [[nodiscard]] const PragmaInfo*    find_pragma(std::string_view) const noexcept override;
    [[nodiscard]] const std::vector<MacroDef>& predefined_macros() const noexcept override {
        return macros_;
    }

    // The list of facts still awaiting compiler verification (Confidence::Assumed).
    // The implementation report enumerates these; a test asserts the list is non-empty and
    // exactly matches what MISSING_INFORMATION.md flagged - so we never silently "verify"
    // an assumption by forgetting it was one.
    [[nodiscard]] std::vector<std::string> pending_compiler_verification() const;

private:
    LayoutRules                rules_;
    std::vector<KeywordInfo>   keywords_;
    std::vector<TypeInfo>      types_;
    std::vector<AttributeInfo> attributes_;
    std::vector<IntrinsicInfo> intrinsics_;
    std::vector<PragmaInfo>    pragmas_;
    std::vector<MacroDef>      macros_;
};

}  // namespace cdi::profile
