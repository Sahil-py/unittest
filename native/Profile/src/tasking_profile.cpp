#include "profile/tasking_profile.h"

namespace cdi::profile {

namespace {
constexpr Confidence kDoc = Confidence::Documented;   // manual states it
constexpr Confidence kAsm = Confidence::Assumed;      // manual does NOT specify it (MISSING_INFO)
}  // namespace

TASKINGProfile::TASKINGProfile() {
    // ========================================================================
    // Layout rules - from layout_rules.json (KB v1.2), confidence preserved.
    // ========================================================================
    rules_.struct_alignment  = StructAlignment::MostRestrictiveMember;  // documented
    rules_.min_struct_align   = 1;
    rules_.tail_padding      = TailPadding::PadToAlignment;
    rules_.packing           = PackingSemantics::ReduceAlignmentAndPadding;
    rules_.empty_record_size = 0;
    rules_.bitfield_unit     = BitFieldUnit::DeclaredType;   // documented

    // --- The KB-03 'assumed' bit-field rules. Manual is silent (MISSING_INFORMATION 3). ---
    // Implemented so layout WORKS, but tagged Assumed -> "Pending Compiler Verification".
    rules_.bitfield_order      = {BitFieldOrder::LsbFirst,      kAsm};
    rules_.bitfield_straddling = {Straddling::Forbidden,        kAsm};
    rules_.bitfield_zero_width = {ZeroWidth::AlignToNextUnit,   kAsm};

    // --- TASKING-specific packing parameters (layout_rules.json strategyParameters). ---
    rules_.tricore.one_byte_member_struct_align2 = {true, kDoc};   // documented rule...
    rules_.tricore.halfword_packing_enabled      = {true, kDoc};   // ...but the EDGE CASES
    rules_.tricore.halfword_alignment            = {2, kDoc};      //    are under-specified
    rules_.tricore.word_packing_enabled          = {true, kDoc};   //    (MISSING_INFO 5) -
    rules_.tricore.word_alignment                = {4, kDoc};      //    handled in the engine.

    // ========================================================================
    // Attributes - the full __attribute__((...)) set from attributes.json.
    // layout_affecting flags the ones the layout/placement engine must honour.
    // ========================================================================
    constexpr auto A = LayoutAttr::Aligned;
    constexpr auto P = LayoutAttr::Packed;
    constexpr auto N = LayoutAttr::None;
    attributes_ = {
        // name              layout_effect  layout_affecting
        {"abs_addr",         N, false, kDoc},
        {"alias",            N, false, kDoc},
        {"aligned",          A, true,  kDoc},   // aligned(n) / __align(n)
        {"__align",          A, true,  kDoc},
        {"const",            N, false, kDoc},
        {"export",           N, false, kDoc},
        {"flatten",          N, false, kDoc},
        {"format",           N, false, kDoc},
        {"if_jump_tab",      N, true,  kDoc},   // changes initializer emission
        {"jump",             N, false, kDoc},
        {"leaf",             N, false, kDoc},
        {"malloc",           N, false, kDoc},
        {"noinline",         N, false, kDoc},
        {"always_inline",    N, false, kDoc},
        {"noreturn",         N, false, kDoc},
        {"overloadable",     N, false, kDoc},   // parser: name no longer unique
        {"packed",           P, true,  kDoc},   // == __packed__
        {"pic_call",         N, false, kDoc},
        {"protect",          N, false, kDoc},
        {"pure",             N, false, kDoc},
        {"section",          N, true,  kDoc},   // explicit section placement
        {"uncached",         N, false, kDoc},   // implied by _Atomic
        {"used",             N, false, kDoc},
        {"unused",           N, false, kDoc},
        {"weak",             N, false, kDoc},   // crucial for stub/mock override
    };

    // ========================================================================
    // Keywords - the complete TASKING keyword surface (keywords.json +
    // memory_qualifiers.json). The parser asks the profile what a `__`-token IS and whether
    // it consumes a `(...)`; it never hard-codes the spelling (ADR-002).
    //
    //   kind | layout_effect | confidence | takes_paren_arg | cpp_unsupported
    // ========================================================================
    constexpr auto SQ  = KeywordKind::StorageQualifier;
    constexpr auto TQ  = KeywordKind::TypeQualifier;
    constexpr auto FQ  = KeywordKind::FunctionQualifier;
    constexpr auto TK  = KeywordKind::TypeKeyword;
    keywords_ = {
        // --- Data memory qualifiers (placement; pointers stay 32-bit; not part of type). ---
        {"__near", SQ, N, kDoc, false, false},
        {"__far",  SQ, N, kDoc, false, false},
        {"__a0",   SQ, N, kDoc, false, false},
        {"__a1",   SQ, N, kDoc, false, false},
        {"__a8",   SQ, N, kDoc, false, false},
        {"__a9",   SQ, N, kDoc, false, false},
        {"__mcsram", SQ, N, kDoc, false, true},   // extern-only, C++ unsupported

        // --- Multi-core core-association memory qualifiers (allocation only). ---
        {"__share",    SQ, N, kDoc, false, true},
        {"__clone",    SQ, N, kDoc, false, true},
        {"__private0", SQ, N, kDoc, false, true},   // __private0 .. __private7 family
        {"__private1", SQ, N, kDoc, false, true},
        {"__private2", SQ, N, kDoc, false, true},
        {"__private3", SQ, N, kDoc, false, true},
        {"__private4", SQ, N, kDoc, false, true},
        {"__private5", SQ, N, kDoc, false, true},
        {"__private6", SQ, N, kDoc, false, true},
        {"__private7", SQ, N, kDoc, false, true},

        // --- Type qualifiers. ---
        {"__sat",       TQ, N,                 kDoc, false, false},
        {"__circ",      TQ, N,                 kDoc, false, false},  // circular ptr is 64-bit
        {"__unaligned", TQ, LayoutAttr::Unaligned, kDoc, false, true},
        {"__no_qword",  TQ, N,                 kDoc, false, false},
        {"_Atomic",     TQ, N,                 kDoc, false, false},  // C11; implies uncached
        // SFR bit-field access-width qualifiers - these DO affect record layout/padding.
        {"__sfrbit16",  TQ, LayoutAttr::SfrBit16, kDoc, false, false},
        {"__sfrbit32",  TQ, LayoutAttr::SfrBit32, kDoc, false, false},
        {"__sfrbit64",  TQ, LayoutAttr::SfrBit64, kDoc, false, false},

        // --- Layout attribute keywords (keyword-spelled, distinct from __attribute__). ---
        {"__packed__", KeywordKind::Attribute, LayoutAttr::Packed,  kDoc, false, false},
        {"__align",    KeywordKind::Attribute, LayoutAttr::Aligned, kDoc, true,  false},
        {"__at",       KeywordKind::Attribute, N,                   kDoc, true,  false},

        // --- Function qualifiers. Interrupt/trap family takes a vector/class argument. ---
        {"inline",      FQ, N, kDoc, false, false},
        {"__noinline",  FQ, N, kDoc, false, false},
        {"__indirect",  FQ, N, kDoc, false, false},
        {"__stackparm", FQ, N, kDoc, false, true},
        {"__interrupt",           FQ, N, kDoc, true,  false},
        {"__interrupt_fast",      FQ, N, kDoc, true,  false},
        {"__interrupt8",          FQ, N, kDoc, true,  false},
        {"__interrupt8_fast",     FQ, N, kDoc, true,  false},
        {"__hvinterrupt",         FQ, N, kDoc, true,  false},
        {"__hvinterrupt_fast",    FQ, N, kDoc, true,  false},
        {"__hvinterrupt8",        FQ, N, kDoc, true,  false},
        {"__hvinterrupt8_fast",   FQ, N, kDoc, true,  false},
        {"__trap",         FQ, N, kDoc, true,  false},
        {"__trap_fast",    FQ, N, kDoc, true,  false},
        {"__hvtrap",       FQ, N, kDoc, true,  false},
        {"__syscallfunc",  FQ, N, kDoc, true,  false},
        {"__vector_table", FQ, N, kDoc, true,  false},   // ISR/TSR modifier
        {"__vm",           FQ, N, kDoc, true,  false},
        {"__enable_",      FQ, N, kDoc, false, false},
        {"__bisr_",        FQ, N, kDoc, true,  false},

        // --- Inline assembly + operator. ---
        {"__asm",       KeywordKind::InlineAsm, N, kDoc, false, false},
        {"__bitsizeof", KeywordKind::Operator,  N, kDoc, true,  false},

        // --- Extension type keywords (spelling recognised here; sizes in types_). ---
        {"_Float16",  TK, N, kDoc, false, true},
        {"__fract",   TK, N, kDoc, false, false},
        {"__sfract",  TK, N, kDoc, false, false},
        {"__laccum",  TK, N, kDoc, false, false},
        {"__accum",   TK, N, kDoc, false, false},   // alias of __laccum
        {"__lfract",  TK, N, kDoc, false, true},
        {"__saccum",  TK, N, kDoc, false, true},
        {"__packb",   TK, N, kDoc, false, false},
        {"__packhw",  TK, N, kDoc, false, false},
        {"__pack2hw", TK, N, kDoc, false, false},
        {"_Imaginary", TK, N, kDoc, false, false},
        {"_Complex",   TK, N, kDoc, false, false},
    };

    // ========================================================================
    // Extension types - sizes/alignments from data_types.json. NON-NATURAL alignments:
    // read the align column, not the size column. Confidence Documented (a real ctc, via the
    // validation backend, would promote to Verified; tricore-elf-gcc cannot - natural align).
    // ========================================================================
    constexpr auto FX = PrimitiveClass::FixedPoint;
    constexpr auto PK = PrimitiveClass::Packed;
    types_ = {
        // name        class  size align signed
        {"_Float16",   PrimitiveClass::Float, 2, 2, true,  kDoc},   // binary16, promotes to float
        {"__sfract",   FX, 2, 2, true,  kDoc},   // 1s+15
        {"__fract",    FX, 4, 4, true,  kDoc},   // 1s+31
        {"__laccum",   FX, 8, 4, true,  kDoc},   // 1s+17i+46, align 4 (NOT 8)
        {"__accum",    FX, 8, 4, true,  kDoc},   // alias of __laccum
        {"__packb",    PK, 4, 2, true,  kDoc},   // 4x char,  align 2 (NOT 4)
        {"__packhw",   PK, 4, 2, true,  kDoc},   // 2x short, align 2
        {"__pack2hw",  PK, 8, 4, true,  kDoc},   // 4x short, align 4 (NOT 8)
    };

    // ========================================================================
    // Intrinsics - the COMPLETE set from intrinsic_functions.json (124). Almost all need a
    // host stub for unit testing (they lower to TriCore instructions the host CPU lacks) -
    // stub_required drives the future stub generator. The __builtin_* library forms map to
    // ordinary libc and need no stub.
    // ========================================================================
    intrinsics_ = {
#include "tasking_intrinsics.inc"
    };

    // ========================================================================
    // Pragmas - from pragmas.json. layout_affecting marks #pragma pack / align.
    // ========================================================================
    pragmas_ = {
#include "tasking_pragmas.inc"
    };

    // ========================================================================
    // Predefined macros - the parser seed from predefined_macros.json. These let real
    // TASKING headers (guarded by `#ifdef __TASKING__`, `#if __CTC__` ...) preprocess.
    // __CPU__/__CPU_<X>__/__SFRFILE__ are added once the project's --cpu is known;
    // __STDC_VERSION__ tracks --iso.
    // ========================================================================
    macros_ = {
#include "tasking_macros.inc"
    };
}

ResolvedAbiModel TASKINGProfile::resolve_abi(const BuildCapabilities& caps) const {
    // ========================================================================
    // TASKING TriCore ABI - from data_types.json. NON-NATURAL alignment.
    //
    // Read the alignments carefully. They are the whole reason this profile exists and the
    // single most likely source of a silent layout bug:
    //     int         size 4  ALIGN 2   (NOT 4)
    //     long        size 4  ALIGN 2
    //     float       size 4  ALIGN 2
    //     double      size 8  ALIGN 4   (NOT 8)
    //     long long   size 8  ALIGN 4
    // ========================================================================
    ResolvedAbiModel abi;
    abi.set_endianness(Endianness::Little);
    abi.set_layout_strategy(LayoutStrategyId::TriCoreRecordLayout);

    // Sizes/alignments are DOCUMENTED. They become VERIFIED only when a real ctc confirms
    // them through the validation backend. tricore-elf-gcc cannot: it natural-aligns.
    const Confidence c = kDoc;
    auto s = [&](std::uint32_t sz, std::uint32_t al, bool sg) { return ScalarAbi{sz, al, sg, c}; };

    abi.set_scalar(ScalarType::Bool,             s(1, 1, false));

    // --uchar : char signedness (documented option-dependence, KB-04).
    const bool char_signed = !caps.char_unsigned;
    abi.set_char_signed(char_signed);
    abi.set_scalar(ScalarType::Char,             s(1, 1, char_signed));
    abi.set_scalar(ScalarType::SignedChar,       s(1, 1, true));
    abi.set_scalar(ScalarType::UnsignedChar,     s(1, 1, false));

    abi.set_scalar(ScalarType::Short,            s(2, 2, true));
    abi.set_scalar(ScalarType::UnsignedShort,    s(2, 2, false));
    abi.set_scalar(ScalarType::Int,              s(4, 2, true));    // <-- NON-NATURAL align 2
    abi.set_scalar(ScalarType::UnsignedInt,      s(4, 2, false));
    abi.set_scalar(ScalarType::Long,             s(4, 2, true));    // <-- align 2
    abi.set_scalar(ScalarType::UnsignedLong,     s(4, 2, false));
    abi.set_scalar(ScalarType::LongLong,         s(8, 4, true));    // <-- align 4
    abi.set_scalar(ScalarType::UnsignedLongLong, s(8, 4, false));
    abi.set_scalar(ScalarType::Float16,          s(2, 2, true));
    abi.set_scalar(ScalarType::Float,            s(4, 2, true));    // <-- align 2
    abi.set_scalar(ScalarType::Double,           s(8, 4, true));    // <-- align 4
    abi.set_scalar(ScalarType::LongDouble,       s(8, 4, true));
    abi.set_scalar(ScalarType::Pointer,          s(4, 4, false));   // pointers align 4 (documented)

    // --signed-bitfields : TASKING plain int bit-fields are UNSIGNED by default (KB-01
    // corrected), SIGNED with the flag. This option genuinely changes the ABI here.
    abi.set_plain_bitfield_signed(caps.signed_bitfields);

    // --integer-enumeration : default is "smallest suitable" (8/16/32/64!); the flag
    // forces 32-bit. So enum_uses_smallest is true UNLESS the flag is set.
    abi.set_enum_smallest(!caps.integer_enumeration);

    // The whole model is at best Documented, and drops to Assumed if any consumed layout
    // rule is assumed. The layout strategy folds in the rule confidence; here we report the
    // ABI-scalar confidence, which is Documented.
    abi.set_overall_confidence(c);
    return abi;
}

std::vector<std::string> TASKINGProfile::pending_compiler_verification() const {
    // The facts implemented at Confidence::Assumed - i.e. still awaiting a real ctc.
    // Kept in lock-step with MISSING_INFORMATION.md 3 & 5. A test pins this list so an
    // assumption cannot be quietly "promoted" by being forgotten.
    std::vector<std::string> pending;
    auto add_if_assumed = [&](const char* name, Confidence c) {
        if (c == Confidence::Assumed) pending.emplace_back(name);
    };
    add_if_assumed("bitfield_order (LSB-first)",           rules_.bitfield_order.confidence);
    add_if_assumed("bitfield_straddling (forbidden)",      rules_.bitfield_straddling.confidence);
    add_if_assumed("bitfield_zero_width (align to unit)",  rules_.bitfield_zero_width.confidence);
    return pending;
}

const KeywordInfo* TASKINGProfile::find_keyword(std::string_view lexeme) const noexcept {
    for (const auto& k : keywords_) if (k.lexeme == lexeme) return &k;
    return nullptr;
}
const TypeInfo* TASKINGProfile::find_type(std::string_view name) const noexcept {
    for (const auto& t : types_) if (t.name == name) return &t;
    return nullptr;
}
const AttributeInfo* TASKINGProfile::find_attribute(std::string_view name) const noexcept {
    for (const auto& a : attributes_) if (a.name == name) return &a;
    // The __name__ shorthand (attributes.json): `__noreturn__` == `noreturn`. TASKING accepts
    // it for any attribute whose name does not already begin with an underscore. Strip a
    // matching `__`...`__` wrapper and retry. Validated against the production ECU, which uses
    // __noreturn__ / __noinline__ / __jump__.
    if (name.size() > 4 && name.substr(0, 2) == "__" && name.substr(name.size() - 2) == "__") {
        const std::string_view bare = name.substr(2, name.size() - 4);
        for (const auto& a : attributes_) if (a.name == bare) return &a;
    }
    return nullptr;
}
const IntrinsicInfo* TASKINGProfile::find_intrinsic(std::string_view name) const noexcept {
    for (const auto& i : intrinsics_) if (i.name == name) return &i;
    return nullptr;
}
const PragmaInfo* TASKINGProfile::find_pragma(std::string_view name) const noexcept {
    for (const auto& p : pragmas_) if (p.name == name) return &p;
    return nullptr;
}

}  // namespace cdi::profile
