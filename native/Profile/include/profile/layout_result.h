// profile/layout_result.h - the output of the layout engine.
//
// PURPOSE
//   The computed layout of a record: size, alignment, and each member's byte (and, for
//   bit-fields, bit) offset. This is the thing the conformance suite diffs against DWARF.
//
// RESPONSIBILITY  Hold layout facts. No logic.
// DEPENDENCIES  Core only.
// THREAD SAFETY  Immutable once returned. Shareable.
// COMPLEXITY  O(members) to build; O(1) to read.

#pragma once

#include "core/diagnostic.h"

#include <cstdint>
#include <string>
#include <vector>

namespace cdi::profile {

// Where one member ended up.
struct MemberLayout {
    std::string   name;
    std::uint32_t byte_offset = 0;

    // Bit-fields only. -1 for a normal member.
    //   bit_offset : the bit position of the field's LSB (or MSB - order is ABI-defined),
    //                measured from the start of the containing allocation unit at
    //                byte_offset. Matches DWARF DW_AT_data_bit_offset semantics so the
    //                conformance suite can diff directly.
    std::int32_t  bit_offset = -1;
    std::int32_t  bit_width  = -1;

    [[nodiscard]] bool is_bitfield() const noexcept { return bit_width >= 0; }
};

// The layout of a whole record (or scalar/array queried through the same path).
struct LayoutResult {
    std::uint32_t size  = 0;   // sizeof, in bytes (a multiple of align)
    std::uint32_t align = 0;   // alignof, in bytes

    std::vector<MemberLayout> members;

    // True only if the layout is fully computed and trustworthy. False means a diagnostic
    // was raised and the numbers must NOT be relied on. The engine NEVER guesses an offset
    // (D-07): an un-layoutable record returns valid=false, not a plausible-looking wrong
    // answer.
    bool valid = false;

    [[nodiscard]] const MemberLayout* find(std::string_view name) const noexcept {
        for (const auto& m : members) {
            if (m.name == name) return &m;
        }
        return nullptr;
    }
};

}  // namespace cdi::profile
