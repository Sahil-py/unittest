// profile/standard_c_layout.h - the reference layout strategy.
//
// PURPOSE
//   Compute record layout using standard C rules, CONFIGURED by LayoutRules. Works for
//   natural-alignment ABIs (StandardC) and is the base algorithm most compilers need.
//
// RESPONSIBILITY  ILayoutStrategy::compute for the "standard" family.
// DEPENDENCIES  Core, profile/* value types. No parser, no Model.
// THREAD SAFETY  Stateless. One instance serves all threads.
// COMPLEXITY  O(members) per record; recursion only into nested records (finite depth).
//
// WHAT IT HANDLES  primitives, pointers, arrays, structs, unions, enums, nested records,
//   anonymous members (a member whose type is an unnamed record), bit-fields (unit,
//   order, straddling, zero-width), packed members/records, __align/aligned, tail padding.

#pragma once

#include "profile/layout_strategy.h"

namespace cdi::profile {

// NOT `final`: TriCoreRecordLayout inherits and overrides finalize_record_align() only.
class StandardCLayout : public ILayoutStrategy {
public:
    [[nodiscard]] LayoutStrategyId id() const noexcept override {
        return LayoutStrategyId::StandardCLayout;
    }
    [[nodiscard]] std::string_view name() const noexcept override { return "StandardCLayout"; }

    [[nodiscard]] LayoutResult compute(const TypeDesc&         type,
                                       const ResolvedAbiModel& abi,
                                       const LayoutRules&      rules,
                                       core::DiagnosticSink*   diags) const override;

protected:
    // Compute size+align of any type (no member offsets). Used for members and elements.
    // Returns {size, align, ok}. ok=false => un-layoutable (never guessed).
    struct SizeAlign { std::uint32_t size = 0; std::uint32_t align = 0; bool ok = false; };
    [[nodiscard]] SizeAlign size_align_of(const TypeDesc& t, const ResolvedAbiModel& abi,
                                          const LayoutRules& rules) const;

    // Record layout, shared by struct and union. Virtual hooks let TriCoreRecordLayout
    // reuse the whole algorithm and override ONLY the record-alignment/packing decision -
    // which is the sole thing TASKING does differently. (No copy-paste of the bit-field
    // and offset logic; that would be a second place for a bug to hide.)
    [[nodiscard]] LayoutResult layout_record(const TypeDesc& t, const ResolvedAbiModel& abi,
                                             const LayoutRules& rules,
                                             core::DiagnosticSink* diags) const;

    // Hook: the final alignment a record is rounded to. StandardC returns
    // most_restrictive. TriCore may bump it for halfword/word packing.
    [[nodiscard]] virtual std::uint32_t finalize_record_align(
        const TypeDesc& record, std::uint32_t most_restrictive_member_align,
        bool has_only_1byte_members, std::uint32_t computed_size,
        const ResolvedAbiModel& abi, const LayoutRules& rules) const;
};

}  // namespace cdi::profile
