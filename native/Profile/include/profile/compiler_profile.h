// profile/compiler_profile.h - the CompilerProfile interface. (ADR-001, ADR-013, ADR-015)
//
// PURPOSE
//   The single compiler-specific object. It carries a compiler's neutral knowledge -
//   keywords, types, attributes, pragmas, intrinsics - and, crucially, knows how to
//   DERIVE its ABI for a given option set.
//
// RESPONSIBILITY
//   Serve compiler facts as neutral data, and resolve an ABI. It performs no I/O, spawns
//   no process, and constructs no compiler flag (those belong to the Toolchain Adapter).
//
// DEPENDENCIES  Core, profile/* value types. Nothing from Frontend/Model/Analysis.
//
// THREAD SAFETY
//   Immutable after construction. A profile is built once and served concurrently to every
//   parser/resolver/generator thread. resolve_abi() is const and allocates nothing shared.
//
// COMPLEXITY
//   Lookups O(1)/O(log n). resolve_abi() O(scalar count) - a handful of fields.
//
// THE TWO ADRs THIS INTERFACE ENCODES
//   ADR-013: the compiler is the source of truth for the KB; every ABI fact carries a
//            Confidence, so a documented/assumed value is never mistaken for verified.
//   ADR-015: a profile does not HAVE an ABI - resolve_abi(capabilities) DERIVES one, so a
//            layout is correct under the customer's actual flags, not just the defaults.

#pragma once

#include "profile/abi_model.h"
#include "profile/compiler_identity.h"
#include "profile/language_dialect.h"
#include "profile/target_architecture.h"
#include "profile/build_capabilities.h"
#include "profile/confidence.h"
#include "profile/layout_rules.h"

#include <string_view>
#include <vector>

namespace cdi::profile {

// The neutral classification of a compiler keyword. The parser asks the profile what a
// `__`-token IS; it never hard-codes the spelling (ADR-002).
enum class KeywordKind : std::uint8_t {
    Unknown = 0,
    StorageQualifier,   // __near, __far, __a0 ...  (memory placement)
    TypeQualifier,      // __sat, __circ, __unaligned ...
    FunctionQualifier,  // __interrupt, __trap, __inline ...
    Attribute,          // __packed__, __align ...
    Intrinsic,          // __min, __mtcr ...  (parsed as a call, tagged later)
    InlineAsm,          // __asm
    TypeKeyword,        // __fract, __packb ...  (an extension type)
    Operator,           // __bitsizeof ...  (a sizeof-like operator over a type/expr)
};

struct KeywordInfo {
    std::string_view lexeme;
    KeywordKind      kind = KeywordKind::Unknown;
    // How layout should treat this keyword when it appears as an attribute (else None).
    LayoutAttr       layout_effect = LayoutAttr::None;
    Confidence       confidence = Confidence::Documented;
    // Whether the keyword syntactically CONSUMES a parenthesised argument, e.g.
    // `__interrupt(3)`, `__at(0x8000)`, `__align(8)`, `__bisr_(2)`. The parser MUST know
    // this to tokenise real TASKING source: without it, the `(...)` after `__interrupt`
    // is mis-parsed as a call or a parenthesised declarator. Trailing/default false keeps
    // the common no-argument keywords terse.
    bool             takes_paren_arg = false;
    // Not accepted by the TASKING C++ compiler (ctc vs cptc). Recorded so a C++ TU that
    // uses it can be diagnosed rather than silently mislaid. Advisory; does not affect C.
    bool             cpp_unsupported = false;
};

// An extension/builtin type the profile knows (e.g. __fract, or the standard scalars).
struct TypeInfo {
    std::string_view name;
    PrimitiveClass   prim_class = PrimitiveClass::Void;
    std::uint32_t    size  = 0;
    std::uint32_t    align = 0;
    bool             is_signed = false;
    Confidence       confidence = Confidence::Documented;
};

struct AttributeInfo {
    std::string_view name;
    LayoutAttr       layout_effect = LayoutAttr::None;
    bool             layout_affecting = false;
    Confidence       confidence = Confidence::Documented;
};

struct IntrinsicInfo {
    std::string_view name;
    bool             stub_required = false;   // needs host emulation for unit testing
    Confidence       confidence = Confidence::Documented;
};

// A #pragma the profile recognises. The parser needs to know at least which pragmas change
// record layout (pack/align) versus which are codegen/linker hints it can carry as metadata.
struct PragmaInfo {
    std::string_view name;
    bool             layout_affecting = false;   // #pragma pack / align alter struct layout
    Confidence       confidence = Confidence::Documented;
};

// A predefined macro the preprocessor must seed so real TASKING headers (guarded by
// `#ifdef __TASKING__`, `#if __CTC__` ...) preprocess correctly. Value is the default seed;
// a build may override some (e.g. __CPU__) once the project's --cpu is known.
struct MacroDef {
    std::string_view name;
    std::string_view value;
};

class CompilerProfile {
public:
    virtual ~CompilerProfile() = default;

    // --- Identity ---
    [[nodiscard]] virtual std::string_view id() const noexcept = 0;        // "standard-c", "tasking/tc1.8"
    [[nodiscard]] virtual std::string_view display_name() const noexcept = 0;

    // --- Identity (ADR-016 §3.1). A configured FACT, not a derivation. ---
    //
    // PURE on purpose. `predefined_macros()` below defaults to "none" so a minimal profile need not
    // implement it - and that default is exactly why StandardCProfile silently supplied zero macros
    // and the engine analysed a different program than GCC compiled. A profile must not be able to
    // omit its own identity by accident; if it does not know, it must say so explicitly with
    // CompilerVendor::Unknown.
    [[nodiscard]] virtual const CompilerIdentity& identity() const noexcept = 0;

    // --- ABI derivation (ADR-015). THE method that makes correctness option-aware. ---
    //
    // Returns the fully-resolved ABI for the given options. The result's
    // overall_confidence() reflects the weakest fact that fed it.
    [[nodiscard]] virtual ResolvedAbiModel resolve_abi(const BuildCapabilities& caps) const = 0;

    // --- Architecture derivation (ADR-016 §3.2 / C1). THE SAME PATTERN as resolve_abi. ---
    //
    // A profile does not HAVE an architecture; it RESOLVES one. `caps` is the question, the return
    // value is the answer. Returned BY VALUE and immutable: never cache one on a profile, or the
    // fact exists in two places and they can silently disagree (ADR-016 Rule 2).
    //
    // The default is ArchFamily::Unknown, which is HONEST rather than convenient: a profile that
    // models no particular machine must say so, and Unknown renders NO architecture macro
    // (ADR-016 Rule 6 - unknown is preferable to guessed). Note the contrast with
    // predefined_macros() below, whose empty default asserts "there are none" - a FALSE claim, and
    // the reason StandardCProfile silently supplied zero macros. "I don't know" and "there are
    // none" are different statements; only the first is safe as a default.
    [[nodiscard]] virtual TargetArchitecture resolve_architecture(
        const BuildCapabilities& /*caps*/) const {
        return TargetArchitecture{};
    }

    // Convenience: the architecture under DEFAULT options. Mirrors default_abi().
    [[nodiscard]] TargetArchitecture default_architecture() const {
        return resolve_architecture(BuildCapabilities::defaults());
    }

    // --- Language derivation (ADR-016 §3.7 / C2+C3). The THIRD resolver, same pattern. ---
    //
    // Completes the ADR-015 triple: caps is the question; ABI, architecture and dialect are the
    // three answers. Returned BY VALUE and immutable; never cached on a profile.
    //
    // The default is an all-Unknown dialect. A profile that documents no language behaviour must
    // say so rather than inherit someone else's C17: `caps.iso == Unspecified` means "the user
    // stated nothing", NOT "C17" - only a profile's own DOCUMENTED default may fill that in.
    [[nodiscard]] virtual LanguageDialect resolve_language(const BuildCapabilities& /*caps*/) const {
        return LanguageDialect{};
    }

    // Convenience: the dialect under DEFAULT options. Mirrors default_abi().
    [[nodiscard]] LanguageDialect default_language() const {
        return resolve_language(BuildCapabilities::defaults());
    }

    // Convenience: the ABI under DEFAULT options. This is exactly what IDM
    // CompilerProfile.abi meant in v1.1 - redefined by ADR-015 as "the default-option ABI".
    [[nodiscard]] ResolvedAbiModel default_abi() const {
        return resolve_abi(BuildCapabilities::defaults());
    }

    // --- Layout rules (the DATA that parameterises the strategy). ---
    [[nodiscard]] virtual const LayoutRules& layout_rules() const noexcept = 0;
    [[nodiscard]] virtual LayoutStrategyId layout_strategy_id() const noexcept = 0;

    // --- Neutral knowledge registries. Empty is a valid answer for a minimal profile. ---
    [[nodiscard]] virtual const KeywordInfo*   find_keyword(std::string_view lexeme) const noexcept = 0;
    [[nodiscard]] virtual const TypeInfo*      find_type(std::string_view name) const noexcept = 0;
    [[nodiscard]] virtual const AttributeInfo* find_attribute(std::string_view name) const noexcept = 0;
    [[nodiscard]] virtual const IntrinsicInfo* find_intrinsic(std::string_view name) const noexcept = 0;

    // --- Pragmas and predefined macros. OPTIONAL: default to "none", so a minimal profile
    //     (StandardCProfile) need not implement them. A production profile (TASKING) does. ---
    [[nodiscard]] virtual const PragmaInfo* find_pragma(std::string_view /*name*/) const noexcept {
        return nullptr;
    }
    [[nodiscard]] virtual const std::vector<MacroDef>& predefined_macros() const noexcept {
        static const std::vector<MacroDef> kNone;
        return kNone;
    }
};

}  // namespace cdi::profile
