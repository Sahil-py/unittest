// profile/standard_c_profile.h - the reference CompilerProfile.
//
// PURPOSE
//   A complete, natural-alignment ISO-C profile. The reference every other profile is
//   measured against, and the one we can VERIFY today with tricore-elf-gcc (which uses
//   natural alignment - proven by DWARF: int aligns to 4, sizeof{char;int;short}==12).
//
// RESPONSIBILITY
//   Serve standard C facts; resolve the standard ILP32 ABI (option-aware). Select the
//   StandardCLayout strategy.
//
// DEPENDENCIES  Core, profile/*. No Frontend/Model.
//
// THREAD SAFETY
//   Immutable after construction. The registries are built once in the constructor and
//   only read thereafter. Safe to share across all threads.
//
// COMPLEXITY  resolve_abi O(1); lookups O(n) over small fixed tables (n < 20).
//
// ABI CHOICE
//   ILP32, natural alignment, little-endian. This matches tricore-elf-gcc, which is the
//   whole point: StandardCLayout can reach Confidence::Verified today, no licence needed.

#pragma once

#include "profile/compiler_profile.h"

#include <vector>

namespace cdi::profile {

class StandardCProfile final : public CompilerProfile {
public:
    StandardCProfile();

    [[nodiscard]] std::string_view id() const noexcept override { return "standard-c"; }

    // ADR-016 §3.1. This profile models ISO C as a host reference, NOT a real product, so there is
    // no vendor and no version to state. Vendor::Unknown and an unknown version are the honest
    // answers; inventing either would let us render a __GNUC__/_MSC_VER we cannot justify
    // (ADR-016 Rule 6: unknown is preferable to guessed).
    [[nodiscard]] const CompilerIdentity& identity() const noexcept override {
        static const CompilerIdentity kIdentity{
            CompilerVendor::Unknown, "standard-c", CompilerVersion{}, "", Confidence::Assumed};
        return kIdentity;
    }

    // ADR-016 §3.2 / C1. This profile models ISO C as a host reference; it targets no particular
    // machine, and BuildCapabilities carries no target selector, so the architecture is UNKNOWN.
    //
    // Stated explicitly rather than inherited from the base default, so that "we do not know" is a
    // decision on the record instead of an omission. Unknown renders no architecture macro - which
    // is exactly why FreeRTOS gets no __x86_64__ until a target is supplied. Defaulting to X86_64
    // "because the host is x86-64" would pass FreeRTOS and silently corrupt every cross target
    // (ADR-016 §7, Rule 6).
    [[nodiscard]] TargetArchitecture resolve_architecture(
        const BuildCapabilities& /*caps*/) const override {
        return TargetArchitecture{};   // ArchFamily::Unknown
    }

    // ADR-016 §3.7. This profile models ISO C as a host reference and documents NO default C
    // standard, so nothing here may be invented:
    //
    //   * iso_version : honoured when the user STATES one (an ISO version is standard-neutral, so
    //     we can carry it faithfully); Unspecified => UNKNOWN, never a defaulted C17.
    //   * hosting     : NOT documented for this profile => Unknown. This is exactly why Hosting is
    //     a tri-state: a bool would force us to invent hosted or freestanding here.
    //   * facilities  : nothing documented => every facility stays Unknown (known_ mask empty).
    //
    // Confidence is Assumed: this profile describes no real product.
    [[nodiscard]] LanguageDialect resolve_language(const BuildCapabilities& caps) const override {
        return LanguageDialect{
            iso_version_of(caps.iso),                      // Unspecified => kIsoVersionUnknown
            Hosting::Unknown,
            caps.gnu_extensions ? LE_Gnu : LE_None,
            caps.strict_iso,
            0u,                                            // known facilities: none
            0u,                                            // absent facilities: none
            Confidence::Assumed};
    }
    [[nodiscard]] std::string_view display_name() const noexcept override {
        return "Standard C (ILP32, natural alignment)";
    }

    [[nodiscard]] ResolvedAbiModel resolve_abi(const BuildCapabilities& caps) const override;

    [[nodiscard]] const LayoutRules& layout_rules() const noexcept override { return rules_; }
    [[nodiscard]] LayoutStrategyId layout_strategy_id() const noexcept override {
        return LayoutStrategyId::StandardCLayout;
    }

    [[nodiscard]] const KeywordInfo*   find_keyword(std::string_view) const noexcept override;
    [[nodiscard]] const TypeInfo*      find_type(std::string_view) const noexcept override;
    [[nodiscard]] const AttributeInfo* find_attribute(std::string_view) const noexcept override;
    [[nodiscard]] const IntrinsicInfo* find_intrinsic(std::string_view) const noexcept override;

private:
    LayoutRules                rules_;
    std::vector<KeywordInfo>   keywords_;
    std::vector<TypeInfo>      types_;
    std::vector<AttributeInfo> attributes_;
    std::vector<IntrinsicInfo> intrinsics_;
};

}  // namespace cdi::profile
