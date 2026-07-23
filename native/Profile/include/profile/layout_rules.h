// profile/layout_rules.h - the DATA that parameterises a layout strategy.
//
// PURPOSE
//   The neutral, in-memory form of layout_rules.json. It is the knobs a strategy turns:
//   bit-field allocation unit, straddling, order, zero-width behaviour, tail padding,
//   packing semantics, and the TASKING-specific parameters (halfword/word packing).
//
// RESPONSIBILITY  Hold layout rules + their confidence. No logic.
// DEPENDENCIES  Core, profile/confidence.
// THREAD SAFETY  Immutable after construction. Shareable.
// COMPLEXITY  O(1) accessors.
//
// WHY DATA, NOT CODE (ADR-010)
//   Most compilers differ only in these knobs. StandardCLayout is a CONFIGURABLE algorithm
//   driven entirely by this struct; a new compiler that fits the knobs needs zero code.
//   TASKING's halfword auto-packing genuinely has no knob - that is exactly the case that
//   justifies a distinct strategy CLASS (TriCoreRecordLayout).
//
// EVERY RULE CARRIES CONFIDENCE (KB-02): a value we guessed must never look like one the
// compiler verified.

#pragma once

#include "profile/confidence.h"

#include <cstdint>

namespace cdi::profile {

// Where a bit-field's bits are allocated from.
enum class BitFieldUnit : std::uint8_t {
    DeclaredType = 0,   // from a unit the size of the field's declared type (TASKING, C std)
    Int,                // always from an int-sized unit
    Byte,               // byte-by-byte
};

enum class BitFieldOrder : std::uint8_t {
    LsbFirst = 0,       // first field occupies the least-significant bits (little-endian norm)
    MsbFirst,
};

enum class Straddling : std::uint8_t {
    Forbidden = 0,      // a field that would cross a unit boundary starts a new unit
    Allowed,            // a field may span unit boundaries
};

enum class ZeroWidth : std::uint8_t {
    AlignToNextUnit = 0,  // a :0 field forces the next field to a fresh allocation unit
    Ignore,
};

enum class TailPadding : std::uint8_t {
    PadToAlignment = 0,   // size rounded up to a multiple of alignment (C standard)
    None,
};

enum class PackingSemantics : std::uint8_t {
    ReduceAlignmentAndPadding = 0,   // packed removes both member alignment and tail padding
    ReduceAlignmentOnly,
};

enum class StructAlignment : std::uint8_t {
    MostRestrictiveMember = 0,   // record aligns to its most-aligned member (C standard)
    Fixed,
};

// A value paired with how much we trust it.
template <typename T>
struct Rule {
    T          value{};
    Confidence confidence = Confidence::Assumed;

    constexpr Rule() = default;
    constexpr Rule(T v, Confidence c) : value(v), confidence(c) {}
    constexpr operator T() const noexcept { return value; }   // read as the bare value
};

// TASKING-specific parameters. Ignored by StandardCLayout; consumed by TriCoreRecordLayout.
struct TriCoreParams {
    // A struct >1 byte made only of 1-byte-aligned members aligns to 2. (Non-standard.)
    Rule<bool> one_byte_member_struct_align2{true, Confidence::Documented};

    // Auto halfword-packing for records with no double/__circ/__laccum/pointer members.
    Rule<bool>          halfword_packing_enabled{true, Confidence::Documented};
    Rule<std::uint32_t> halfword_alignment{2, Confidence::Documented};

    // Word-packing (LD.D/ST.D) for records divisible by 64-bit. Tradeoff-dependent.
    Rule<bool>          word_packing_enabled{true, Confidence::Documented};
    Rule<std::uint32_t> word_alignment{4, Confidence::Documented};
};

struct LayoutRules {
    StructAlignment  struct_alignment = StructAlignment::MostRestrictiveMember;
    std::uint32_t    min_struct_align = 1;
    TailPadding      tail_padding     = TailPadding::PadToAlignment;
    PackingSemantics packing          = PackingSemantics::ReduceAlignmentAndPadding;
    std::uint32_t    empty_record_size = 0;

    // Bit-field policy. These are the KB-03 'assumed' values for TASKING; StandardC uses
    // the documented C conventions.
    BitFieldUnit               bitfield_unit      = BitFieldUnit::DeclaredType;
    Rule<BitFieldOrder>        bitfield_order     {BitFieldOrder::LsbFirst, Confidence::Assumed};
    Rule<Straddling>           bitfield_straddling{Straddling::Forbidden,   Confidence::Assumed};
    Rule<ZeroWidth>            bitfield_zero_width{ZeroWidth::AlignToNextUnit, Confidence::Assumed};

    TriCoreParams tricore{};

    // The weakest confidence across all rules that a given strategy actually reads.
    // Strategies compute this and fold it into ResolvedAbiModel::overall_confidence so a
    // report can say "this layout depended on assumptions".
    [[nodiscard]] Confidence min_confidence_standard() const noexcept {
        // StandardCLayout reads only the standard C bit-field rules.
        return weakest(weakest(bitfield_order.confidence, bitfield_straddling.confidence),
                       bitfield_zero_width.confidence);
    }

    [[nodiscard]] Confidence min_confidence_tricore() const noexcept {
        Confidence c = min_confidence_standard();
        c = weakest(c, tricore.one_byte_member_struct_align2.confidence);
        c = weakest(c, tricore.halfword_packing_enabled.confidence);
        c = weakest(c, tricore.word_packing_enabled.confidence);
        return c;
    }
};

}  // namespace cdi::profile
