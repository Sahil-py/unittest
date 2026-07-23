// profile/abi_model.h - the resolved ABI and its confidence.
//
// PURPOSE
//   A concrete, fully-resolved description of a compiler's ABI - scalar sizes, alignments,
//   pointer model, endianness, bit-field policy - as it applies UNDER A SPECIFIC SET OF
//   BUILD OPTIONS.
//
// RESPONSIBILITY
//   Hold ABI facts. It is DATA, produced by CompilerProfile::resolve_abi(capabilities).
//   It performs no logic beyond trivial lookups.
//
// DEPENDENCIES
//   Core only.
//
// THREAD SAFETY
//   Immutable after resolution. Freely shareable across threads.
//
// COMPLEXITY
//   All accessors O(1).
//
// WHY THIS IS "RESOLVED" AND NOT JUST "THE ABI"  (ADR-015)
//   A CompilerProfile does not HAVE an ABI - it knows how to DERIVE one. Ordinary TASKING
//   options change the ABI itself:
//     --uchar             char becomes unsigned
//     --signed-bitfields  plain int bit-fields become signed
//     --integer-enumeration  every enum becomes 32-bit (default: smallest suitable, 8..64!)
//     --tradeoff          changes struct word-packing
//   So a layout computed against the wrong option set is silently wrong. A ResolvedAbiModel
//   is the ABI for ONE option set, and it carries which options produced it.

#pragma once

#include "profile/confidence.h"
#include "profile/type_desc.h"

#include <cstdint>

namespace cdi::profile {

enum class Endianness : std::uint8_t { Little = 0, Big };

// The identifiers a layout strategy is selected by. A STRING id, resolved through the
// registry - never a compiler-name switch (ADR-001/ADR-010).
enum class LayoutStrategyId : std::uint8_t {
    StandardCLayout = 0,
    TriCoreRecordLayout,
};

// One resolved scalar type: the numbers the layout engine actually uses.
struct ScalarAbi {
    std::uint32_t size  = 0;   // bytes
    std::uint32_t align = 0;   // bytes - MAY be non-natural (TASKING int size 4 / align 2)
    bool          is_signed = false;
    Confidence    confidence = Confidence::Assumed;
};

// Which scalar we are asking about. Neutral names.
enum class ScalarType : std::uint8_t {
    Bool = 0,
    Char, SignedChar, UnsignedChar,
    Short, UnsignedShort,
    Int, UnsignedInt,
    Long, UnsignedLong,
    LongLong, UnsignedLongLong,
    Float16, Float, Double, LongDouble,
    Pointer,
    Count_
};

// The fully-resolved ABI for one (profile, options) pair.
class ResolvedAbiModel {
public:
    ResolvedAbiModel() = default;

    // --- Setters used only by CompilerProfile::resolve_abi during construction. ---
    void set_scalar(ScalarType t, ScalarAbi abi) noexcept {
        scalars_[static_cast<std::size_t>(t)] = abi;
    }
    void set_endianness(Endianness e) noexcept { endianness_ = e; }
    void set_layout_strategy(LayoutStrategyId s) noexcept { layout_strategy_ = s; }
    void set_char_signed(bool s) noexcept { char_signed_ = s; }
    void set_plain_bitfield_signed(bool s) noexcept { plain_bitfield_signed_ = s; }
    void set_enum_smallest(bool smallest) noexcept { enum_smallest_ = smallest; }
    void set_overall_confidence(Confidence c) noexcept { overall_confidence_ = c; }

    // --- Accessors. O(1). ---
    [[nodiscard]] const ScalarAbi& scalar(ScalarType t) const noexcept {
        return scalars_[static_cast<std::size_t>(t)];
    }
    [[nodiscard]] Endianness endianness() const noexcept { return endianness_; }
    [[nodiscard]] LayoutStrategyId layout_strategy() const noexcept { return layout_strategy_; }

    // char is signed unless --uchar. THIS is why the ABI is option-dependent.
    [[nodiscard]] bool char_is_signed() const noexcept { return char_signed_; }

    // Plain `int` bit-fields: unsigned by default (TASKING), signed with --signed-bitfields.
    // The KB v1.1 defect had this backwards (KB-01); it is corrected here in code.
    [[nodiscard]] bool plain_bitfield_is_signed() const noexcept { return plain_bitfield_signed_; }

    // Enum sizing: "smallest suitable" (default) vs fixed 32-bit (--integer-enumeration).
    [[nodiscard]] bool enum_uses_smallest() const noexcept { return enum_smallest_; }

    [[nodiscard]] std::uint32_t pointer_size() const noexcept {
        return scalar(ScalarType::Pointer).size;
    }
    [[nodiscard]] std::uint32_t pointer_align() const noexcept {
        return scalar(ScalarType::Pointer).align;
    }

    // The weakest confidence of any fact in this model. If ANY input was 'assumed', the
    // whole resolved ABI is at best 'assumed' - you cannot be more certain than your least
    // certain premise. This is what a report surfaces so a user never mistakes a guess for
    // ground truth (ADR-013 / A-02).
    [[nodiscard]] Confidence overall_confidence() const noexcept { return overall_confidence_; }

private:
    ScalarAbi        scalars_[static_cast<std::size_t>(ScalarType::Count_)]{};
    Endianness       endianness_            = Endianness::Little;
    LayoutStrategyId layout_strategy_       = LayoutStrategyId::StandardCLayout;
    bool             char_signed_           = true;
    bool             plain_bitfield_signed_ = false;  // TASKING default: unsigned (KB-01)
    bool             enum_smallest_         = true;
    Confidence       overall_confidence_    = Confidence::Assumed;
};

}  // namespace cdi::profile
