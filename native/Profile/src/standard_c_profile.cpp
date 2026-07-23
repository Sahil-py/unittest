#include "profile/standard_c_profile.h"

namespace cdi::profile {

namespace {

// Standard C attributes recognised (GNU-compatible). Neutral layout effect only.
constexpr Confidence kDoc = Confidence::Documented;

}  // namespace

StandardCProfile::StandardCProfile() {
    // --- Layout rules: standard C conventions, all DOCUMENTED (not guessed). ---
    // StandardCLayout reads only the standard bit-field rules, so these are the ones that
    // determine its min-confidence. They are C-standard behaviour, hence Documented.
    rules_.struct_alignment  = StructAlignment::MostRestrictiveMember;
    rules_.min_struct_align  = 1;
    rules_.tail_padding      = TailPadding::PadToAlignment;
    rules_.packing           = PackingSemantics::ReduceAlignmentAndPadding;
    rules_.empty_record_size = 0;   // C: 0 (C++ would be 1 - a future profile knob)
    rules_.bitfield_unit         = BitFieldUnit::DeclaredType;
    rules_.bitfield_order        = {BitFieldOrder::LsbFirst,     kDoc};  // little-endian
    rules_.bitfield_straddling   = {Straddling::Forbidden,       kDoc};  // C std: new unit
    rules_.bitfield_zero_width   = {ZeroWidth::AlignToNextUnit,  kDoc};  // C std

    // --- Attributes (GNU-compatible). ---
    attributes_ = {
        {"packed",   LayoutAttr::Packed,   true,  kDoc},
        {"aligned",  LayoutAttr::Aligned,  true,  kDoc},
    };

    // --- Keywords: standard C has no extension keywords. Empty is correct and complete. ---
    keywords_.clear();

    // --- Types: the standard scalars, for completeness of the catalogue. ---
    // (The authoritative sizes for layout come from resolve_abi; this table is for the
    //  parser's benefit when it needs a named type's facts.)
    types_ = {
        {"_Bool",              PrimitiveClass::Bool,    1, 1, false, kDoc},
        {"char",               PrimitiveClass::Integer, 1, 1, true,  kDoc},
        {"signed char",        PrimitiveClass::Integer, 1, 1, true,  kDoc},
        {"unsigned char",      PrimitiveClass::Integer, 1, 1, false, kDoc},
        {"short",              PrimitiveClass::Integer, 2, 2, true,  kDoc},
        {"unsigned short",     PrimitiveClass::Integer, 2, 2, false, kDoc},
        {"int",                PrimitiveClass::Integer, 4, 4, true,  kDoc},
        {"unsigned int",       PrimitiveClass::Integer, 4, 4, false, kDoc},
        {"long",               PrimitiveClass::Integer, 4, 4, true,  kDoc},
        {"unsigned long",      PrimitiveClass::Integer, 4, 4, false, kDoc},
        {"long long",          PrimitiveClass::Integer, 8, 8, true,  kDoc},
        {"unsigned long long", PrimitiveClass::Integer, 8, 8, false, kDoc},
        {"float",              PrimitiveClass::Float,   4, 4, true,  kDoc},
        {"double",             PrimitiveClass::Float,   8, 8, true,  kDoc},
    };

    // --- Intrinsics: standard C has none. ---
    intrinsics_.clear();
}

ResolvedAbiModel StandardCProfile::resolve_abi(const BuildCapabilities& caps) const {
    // ILP32, NATURAL alignment (align == size), little-endian. This is what
    // tricore-elf-gcc does, which is exactly why this profile is verifiable today.
    ResolvedAbiModel abi;
    abi.set_endianness(Endianness::Little);
    abi.set_layout_strategy(LayoutStrategyId::StandardCLayout);

    // Everything here is C-standard behaviour -> Documented. It BECOMES Verified for a
    // given (size, align) only once a compiler confirms it via the validation backend.
    const Confidence c = kDoc;
    auto scalar = [&](std::uint32_t sz, std::uint32_t al, bool sg) {
        return ScalarAbi{sz, al, sg, c};
    };

    abi.set_scalar(ScalarType::Bool,             scalar(1, 1, false));

    // --uchar flips plain char's signedness. THIS is why the ABI is a function of options.
    const bool char_signed = !caps.char_unsigned;
    abi.set_char_signed(char_signed);
    abi.set_scalar(ScalarType::Char,             scalar(1, 1, char_signed));
    abi.set_scalar(ScalarType::SignedChar,       scalar(1, 1, true));
    abi.set_scalar(ScalarType::UnsignedChar,     scalar(1, 1, false));

    abi.set_scalar(ScalarType::Short,            scalar(2, 2, true));
    abi.set_scalar(ScalarType::UnsignedShort,    scalar(2, 2, false));
    abi.set_scalar(ScalarType::Int,              scalar(4, 4, true));   // NATURAL: align 4
    abi.set_scalar(ScalarType::UnsignedInt,      scalar(4, 4, false));
    abi.set_scalar(ScalarType::Long,             scalar(4, 4, true));
    abi.set_scalar(ScalarType::UnsignedLong,     scalar(4, 4, false));
    abi.set_scalar(ScalarType::LongLong,         scalar(8, 8, true));   // NATURAL: align 8
    abi.set_scalar(ScalarType::UnsignedLongLong, scalar(8, 8, false));
    abi.set_scalar(ScalarType::Float16,          scalar(2, 2, true));
    abi.set_scalar(ScalarType::Float,            scalar(4, 4, true));
    abi.set_scalar(ScalarType::Double,           scalar(8, 8, true));   // NATURAL: align 8
    abi.set_scalar(ScalarType::LongDouble,       scalar(8, 8, true));
    abi.set_scalar(ScalarType::Pointer,          scalar(4, 4, false));  // ILP32

    // Plain `int` bit-field signedness.
    //   StandardC follows GCC: plain int bit-fields are SIGNED by default. `--signed-bitfields`
    //   is a TASKING flag and has no effect here, so `caps.signed_bitfields` is intentionally
    //   not consulted for this profile. (It IS consulted by TASKINGProfile.)
    abi.set_plain_bitfield_signed(true);

    // Enum sizing.
    //   StandardC/GCC: enums are int-sized by default (NOT "smallest suitable" - that is a
    //   TASKING behaviour). So `enum_uses_smallest` is false regardless of options here.
    abi.set_enum_smallest(false);

    abi.set_overall_confidence(c);
    return abi;
}

const KeywordInfo* StandardCProfile::find_keyword(std::string_view lexeme) const noexcept {
    for (const auto& k : keywords_) if (k.lexeme == lexeme) return &k;
    return nullptr;
}

const TypeInfo* StandardCProfile::find_type(std::string_view name) const noexcept {
    for (const auto& t : types_) if (t.name == name) return &t;
    return nullptr;
}

const AttributeInfo* StandardCProfile::find_attribute(std::string_view name) const noexcept {
    for (const auto& a : attributes_) if (a.name == name) return &a;
    return nullptr;
}

const IntrinsicInfo* StandardCProfile::find_intrinsic(std::string_view name) const noexcept {
    for (const auto& i : intrinsics_) if (i.name == name) return &i;
    return nullptr;
}

}  // namespace cdi::profile
