// profile/tricore_record_layout.h - the TASKING TriCore layout strategy.
//
// PURPOSE
//   Compute record layout the way TASKING does. It differs from standard C in exactly ONE
//   dimension - record alignment/packing (halfword/word auto-packing) - so it REUSES the
//   entire StandardCLayout algorithm and overrides only finalize_record_align().
//
// RESPONSIBILITY  ILayoutStrategy::compute for TASKING TriCore.
// DEPENDENCIES  StandardCLayout (base). No parser, no Model.
// THREAD SAFETY  Stateless. Shared across threads.
// COMPLEXITY  Same as the base: O(members).
//
// WHY INHERIT RATHER THAN COPY (the correctness point)
//   The member-offset and bit-field logic is where silent layout bugs live. Duplicating it
//   would create a SECOND place for such a bug to hide, and the two copies would drift.
//   TASKING's genuine difference is small and well-isolated (the record alignment/packing
//   decision), so it is a single virtual override - not a fork of the algorithm.
//
//   The NON-NATURAL scalar alignments (int->2, double->4) are NOT in this class at all -
//   they live in the ABI (TASKINGProfile::resolve_abi). The same StandardCLayout offset
//   loop, fed the TASKING ABI, already produces TASKING member offsets. This strategy only
//   adds what the ABI cannot express: the whole-record halfword/word packing rule.

#pragma once

#include "profile/standard_c_layout.h"

namespace cdi::profile {

class TriCoreRecordLayout final : public StandardCLayout {
public:
    [[nodiscard]] LayoutStrategyId id() const noexcept override {
        return LayoutStrategyId::TriCoreRecordLayout;
    }
    [[nodiscard]] std::string_view name() const noexcept override { return "TriCoreRecordLayout"; }

protected:
    // The ONE override. Applies TASKING's record-alignment rules on top of the standard
    // most-restrictive-member computation:
    //
    //   1. one-byte-member rule: a record > 1 byte made only of 1-byte-aligned members
    //      aligns to 2 (documented, non-standard).
    //   2. halfword packing: a record with no double/__laccum/__circ/pointer members is
    //      halfword (2) packed - permitted because TriCore allows 32-bit access on
    //      halfword boundaries. (Rule documented; edge cases assumed - MISSING_INFO 5.)
    //   3. word packing: a record whose size is divisible by 64-bit is word (4) aligned to
    //      allow LD.D/ST.D. (Tradeoff-dependent; layout must still be word-compatible.)
    [[nodiscard]] std::uint32_t finalize_record_align(
        const TypeDesc& record, std::uint32_t most_restrictive_member_align,
        bool has_only_1byte_members, std::uint32_t computed_size,
        const ResolvedAbiModel& abi, const LayoutRules& rules) const override;
};

}  // namespace cdi::profile
