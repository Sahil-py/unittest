#include "profile/tricore_record_layout.h"

namespace cdi::profile {

namespace {

// Does this type (or any nested member type) DISQUALIFY a record from halfword packing?
// Disqualifying types: double, __laccum, __circ, pointer - i.e. anything requiring true
// word (4-byte) or larger access. (layout_rules.json halfwordPacking.disqualifyingMemberTypes.)
//
// Determined structurally, from the abstract TypeDesc - no parser, no keyword strings.
[[nodiscard]] bool disqualifies_halfword_packing(const TypeDesc& t) noexcept {
    switch (t.kind) {
        case TypeKind::Pointer:
            return true;                                  // pointers need word access
        case TypeKind::Primitive:
            // double / long double (8-byte float) and the __laccum family (8-byte fixed)
            // require word access. Detect by "8-byte scalar that is float or fixed-point".
            if (t.prim_size >= 8 &&
                (t.prim_class == PrimitiveClass::Float ||
                 t.prim_class == PrimitiveClass::FixedPoint)) {
                return true;
            }
            return false;
        case TypeKind::Enum:
            return t.enum_underlying && disqualifies_halfword_packing(*t.enum_underlying);
        case TypeKind::Array:
            return t.pointee && disqualifies_halfword_packing(*t.pointee);
        case TypeKind::Struct:
        case TypeKind::Union:
            for (const MemberDesc& m : t.members) {
                if (m.type && disqualifies_halfword_packing(*m.type)) return true;
            }
            return false;
    }
    return false;
}

}  // namespace

std::uint32_t TriCoreRecordLayout::finalize_record_align(
    const TypeDesc& record, std::uint32_t most_restrictive_member_align,
    bool has_only_1byte_members, std::uint32_t computed_size,
    const ResolvedAbiModel& abi, const LayoutRules& rules) const {

    // Start from the standard C decision, so we never LOWER below what correctness needs.
    std::uint32_t a = most_restrictive_member_align;
    if (a < rules.min_struct_align) a = rules.min_struct_align;
    if (a == 0) a = 1;

    (void)abi;   // scalar alignments already applied via the ABI in the base offset loop

    // A record with an explicit whole-record aligned() attribute takes it verbatim.
    if (has_attr(record.record_attrs, RecordAttr::Aligned) && record.explicit_align > a) {
        return record.explicit_align;
    }

    // A packed / pack2 record is halfword (2) packed regardless of the auto rules, but never
    // below 1. Packed reduces alignment; it does not raise it.
    if (has_attr(record.record_attrs, RecordAttr::Packed) ||
        has_attr(record.record_attrs, RecordAttr::Pack2)) {
        const std::uint32_t hw = rules.tricore.halfword_alignment;   // 2
        return (a < hw) ? a : hw;   // min(a, 2) - packing cannot increase alignment
    }

    const bool hw_ok = !disqualifies_halfword_packing(record);

    // Rule 1: struct > 1 byte, only 1-byte-aligned members -> align 2.
    if (rules.tricore.one_byte_member_struct_align2.value &&
        has_only_1byte_members && computed_size > 1 && hw_ok) {
        if (a < rules.tricore.halfword_alignment) a = rules.tricore.halfword_alignment;   // 2
    }

    // Rule 3: word packing - a record whose size is divisible by 64-bit is word (4) aligned
    // so LD.D/ST.D can be used. (Only meaningful when the record can bear word access.)
    if (rules.tricore.word_packing_enabled.value &&
        computed_size != 0 && (computed_size % 8) == 0) {
        if (a < rules.tricore.word_alignment) a = rules.tricore.word_alignment;   // 4
    }
    // Rule 2 (halfword packing to 2) is subsumed by Rule 1 for the "only small members"
    // case; records containing >=2-byte members already carry >=2 alignment from their
    // members. The disqualifying-type check (hw_ok) guards both.

    return a;
}

}  // namespace cdi::profile
