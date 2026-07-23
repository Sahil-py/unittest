#include "profile/standard_c_layout.h"

#include "core/diagnostic.h"

namespace cdi::profile {

namespace {

constexpr core::DiagCode kLayoutError{"CDI-SEM-0003"};   // "record layout failed" (never guess)

[[nodiscard]] constexpr std::uint32_t align_up(std::uint32_t n, std::uint32_t a) noexcept {
    if (a <= 1) return n;
    return (n + a - 1) & ~(a - 1);
}

// Map a member's declared type + attributes to the alignment it is laid out with.
// Packed/unaligned -> 1. aligned(n) -> max(natural, n). Otherwise natural.
//
// `record_packed` folds in the RECORD-level packed/unaligned attribute: a struct __packed__
// marks ALL members unaligned (equivalent to putting the attribute on each member). Without
// this, `struct __packed__ { char; int; }` would wrongly pad the int - a real bug the
// conformance suite caught.
[[nodiscard]] std::uint32_t member_align(std::uint32_t natural_align,
                                         const MemberDesc& m,
                                         bool record_packed) noexcept {
    if (record_packed ||
        has_attr(m.attrs, LayoutAttr::Packed) || has_attr(m.attrs, LayoutAttr::Unaligned)) {
        // aligned(n) on a member still wins over packing (matches GCC: an explicit higher
        // alignment is honoured even inside a packed struct).
        if (has_attr(m.attrs, LayoutAttr::Aligned) && m.explicit_align > 1) {
            return m.explicit_align;
        }
        return 1;
    }
    std::uint32_t a = natural_align;
    if (has_attr(m.attrs, LayoutAttr::Aligned) && m.explicit_align > a) {
        a = m.explicit_align;
    }
    return a == 0 ? 1 : a;
}

}  // namespace

StandardCLayout::SizeAlign
StandardCLayout::size_align_of(const TypeDesc& t, const ResolvedAbiModel& abi,
                               const LayoutRules& rules) const {
    switch (t.kind) {
        case TypeKind::Primitive:
        case TypeKind::Pointer:
            // Both carry their size/align in the primitive slots (pointers deliberately).
            if (t.prim_size == 0) return {};   // un-layoutable: never invent a size
            return {t.prim_size, t.prim_align == 0 ? 1 : t.prim_align, true};

        case TypeKind::Enum: {
            if (t.enum_underlying == nullptr) return {};
            return size_align_of(*t.enum_underlying, abi, rules);
        }

        case TypeKind::Array: {
            if (t.pointee == nullptr) return {};
            SizeAlign e = size_align_of(*t.pointee, abi, rules);
            if (!e.ok) return {};
            // sizeof(array) = count * sizeof(element); alignof(array) = alignof(element).
            // Overflow-guard the multiply: a corrupt count must not wrap to a small size.
            if (t.array_count != 0 && e.size > (0xFFFFFFFFu / t.array_count)) return {};
            return {static_cast<std::uint32_t>(e.size * t.array_count), e.align, true};
        }

        case TypeKind::Struct:
        case TypeKind::Union: {
            LayoutResult r = layout_record(t, abi, rules, nullptr);
            if (!r.valid) return {};
            return {r.size, r.align, true};
        }
    }
    return {};
}

std::uint32_t StandardCLayout::finalize_record_align(
    const TypeDesc&, std::uint32_t most_restrictive_member_align, bool,
    std::uint32_t, const ResolvedAbiModel&, const LayoutRules& rules) const {
    // Standard C: a record aligns to its most restrictive member, floored by min_struct_align.
    std::uint32_t a = most_restrictive_member_align;
    if (a < rules.min_struct_align) a = rules.min_struct_align;
    return a == 0 ? 1 : a;
}

LayoutResult
StandardCLayout::layout_record(const TypeDesc& t, const ResolvedAbiModel& abi,
                               const LayoutRules& rules, core::DiagnosticSink* diags) const {
    const bool is_union = (t.kind == TypeKind::Union);

    // A record-level packed/pack2/unaligned attribute marks every member unaligned.
    const bool record_packed = has_attr(t.record_attrs, RecordAttr::Packed) ||
                               has_attr(t.record_attrs, RecordAttr::Pack2);

    LayoutResult out;
    out.members.reserve(t.members.size());

    std::uint32_t offset = 0;                 // struct: running byte offset
    std::uint32_t max_size = 0;               // union: largest member size
    std::uint32_t most_restrictive = rules.min_struct_align == 0 ? 1 : rules.min_struct_align;
    bool only_1byte_members = true;

    // Bit-field allocation state (struct only). A bit-field "unit" is an allocation unit of
    // `unit_bytes` starting at `unit_offset`, with `bits_used` consumed from it.
    std::uint32_t unit_offset = 0;
    std::uint32_t unit_bytes  = 0;
    std::uint32_t bits_used   = 0;
    bool          in_unit     = false;

    auto close_bitfield_unit = [&]() {
        if (in_unit) {
            const std::uint32_t end = unit_offset + unit_bytes;
            if (!is_union) offset = end;
            if (unit_bytes > max_size) max_size = unit_bytes;
            in_unit = false;
        }
    };

    for (const MemberDesc& m : t.members) {
        if (m.type == nullptr) {
            if (diags) diags->raise(core::Severity::Error, core::Category::Semantic,
                                    kLayoutError, "member has no type", {});
            return out;   // valid stays false
        }

        SizeAlign sa = size_align_of(*m.type, abi, rules);
        if (!sa.ok) {
            if (diags) diags->raise(core::Severity::Error, core::Category::Semantic,
                                    kLayoutError, "member type is un-layoutable", {});
            return out;
        }

        // ---------------- Bit-field member ----------------
        if (m.is_bitfield()) {
            const std::uint32_t decl_bits = sa.size * 8;

            // A zero-width bit-field closes the current unit and forces the next allocation
            // to a fresh unit (when ZeroWidth::AlignToNextUnit). It occupies no space and
            // has no name in a well-formed program.
            if (m.is_zero_width()) {
                if (rules.bitfield_zero_width.value == ZeroWidth::AlignToNextUnit) {
                    close_bitfield_unit();
                }
                // track alignment contribution of the declared type
                if (sa.align > most_restrictive) most_restrictive = sa.align;
                if (sa.align > 1) only_1byte_members = false;
                continue;
            }

            const std::uint32_t width = static_cast<std::uint32_t>(m.bit_width);
            // A bit-field wider than its declared type is ill-formed; refuse, never guess.
            if (width > decl_bits) {
                if (diags) diags->raise(core::Severity::Error, core::Category::Semantic,
                                        kLayoutError, "bit-field wider than its type", {});
                return out;
            }

            // Decide whether the field fits the current unit, or needs a new one.
            const bool straddles = in_unit && (bits_used + width > unit_bytes * 8);
            const bool need_new_unit =
                !in_unit ||
                (rules.bitfield_straddling.value == Straddling::Forbidden && straddles) ||
                (unit_bytes != sa.size);   // DeclaredType unit: a differently-sized type
                                           // starts its own unit.

            if (need_new_unit) {
                close_bitfield_unit();
                // A new unit begins at the next aligned byte. A packed record forces the
                // unit's alignment to 1 (the bit-fields still pack, just without padding).
                const std::uint32_t unit_align = record_packed ? 1u : sa.align;
                const std::uint32_t base = is_union ? 0 : align_up(offset, unit_align);
                unit_offset = base;
                unit_bytes  = sa.size;
                bits_used   = 0;
                in_unit     = true;
            }

            MemberLayout ml;
            ml.name        = std::string(m.name);
            ml.byte_offset = unit_offset;
            ml.bit_width   = static_cast<std::int32_t>(width);
            // LSB-first: the field's LSB sits at bit `bits_used` from the unit's LSB.
            // MSB-first would mirror it; both are supported via the rule.
            ml.bit_offset  = (rules.bitfield_order.value == BitFieldOrder::LsbFirst)
                                 ? static_cast<std::int32_t>(bits_used)
                                 : static_cast<std::int32_t>(unit_bytes * 8 - bits_used - width);
            out.members.push_back(std::move(ml));

            bits_used += width;
            if (sa.align > most_restrictive) most_restrictive = sa.align;
            if (sa.align > 1) only_1byte_members = false;
            if (is_union && unit_bytes > max_size) max_size = unit_bytes;
            continue;
        }

        // ---------------- Normal member ----------------
        close_bitfield_unit();

        const std::uint32_t ma = member_align(sa.align, m, record_packed);
        if (ma > most_restrictive) most_restrictive = ma;
        if (ma > 1 || sa.align > 1) only_1byte_members = false;

        std::uint32_t member_offset;
        if (is_union) {
            member_offset = 0;                       // all union members overlap at 0
            if (sa.size > max_size) max_size = sa.size;
        } else {
            member_offset = align_up(offset, ma);    // pad up to this member's alignment
            offset = member_offset + sa.size;
        }

        MemberLayout ml;
        ml.name        = std::string(m.name);
        ml.byte_offset = member_offset;
        out.members.push_back(std::move(ml));
    }

    close_bitfield_unit();

    const std::uint32_t raw_size = is_union ? max_size : offset;

    // Record alignment: the hook TriCore overrides. Everything else is shared.
    const std::uint32_t record_align =
        finalize_record_align(t, most_restrictive, only_1byte_members, raw_size, abi, rules);

    // Tail padding: round size up to the record's alignment (unless suppressed).
    std::uint32_t final_size = raw_size;
    if (rules.tail_padding == TailPadding::PadToAlignment) {
        final_size = align_up(raw_size, record_align);
    }

    // An empty record takes the profile's empty_record_size (C: 0, C++: 1).
    if (t.members.empty()) {
        final_size = rules.empty_record_size;
    }

    out.size  = final_size;
    out.align = record_align;
    out.valid = true;
    return out;
}

LayoutResult
StandardCLayout::compute(const TypeDesc& type, const ResolvedAbiModel& abi,
                         const LayoutRules& rules, core::DiagnosticSink* diags) const {
    switch (type.kind) {
        case TypeKind::Struct:
        case TypeKind::Union:
            return layout_record(type, abi, rules, diags);

        // Scalars/arrays/enums have a size+align but no members.
        case TypeKind::Primitive:
        case TypeKind::Pointer:
        case TypeKind::Array:
        case TypeKind::Enum: {
            SizeAlign sa = size_align_of(type, abi, rules);
            LayoutResult r;
            if (!sa.ok) {
                if (diags) diags->raise(core::Severity::Error, core::Category::Semantic,
                                        kLayoutError, "type is un-layoutable", {});
                return r;
            }
            r.size = sa.size;
            r.align = sa.align;
            r.valid = true;
            return r;
        }
    }
    return {};
}

}  // namespace cdi::profile
