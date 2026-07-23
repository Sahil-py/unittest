// profile/layout_strategy.h - the ILayoutStrategy interface. (ADR-010)
//
// PURPOSE
//   The pluggable ALGORITHM that computes record layout. Behaviour, selected by profile
//   DATA (layout_rules), resolved through a registry - never a compiler-name branch.
//
// RESPONSIBILITY
//   ComputeLayout(recordShape, abi, rules) -> LayoutResult. Deterministic and total.
//
// DEPENDENCIES  Core, profile/type_desc, profile/abi_model, profile/layout_result.
//   Explicitly NOT: Frontend, Model, parser. Layout consumes abstract descriptions only.
//
// THREAD SAFETY
//   Implementations MUST be stateless and re-entrant. One strategy instance serves every
//   layout call on every thread. All state lives in arguments and the returned result.
//
// COMPLEXITY  O(members), non-recursive w.r.t. the C type graph (pointers are leaves).
//
// THE CONTRACT (ADR-010, D-07)
//   - DETERMINISTIC: identical (shape, abi, rules) -> identical layout, always. (D1)
//   - TOTAL: every input yields a LayoutResult. On an un-layoutable record, valid=false
//     and a diagnostic is raised. It NEVER guesses an offset.
//   - The Semantic Resolver holds NO layout logic; it calls a strategy and stores the
//     result. This interface is why that separation is real.

#pragma once

#include "profile/abi_model.h"
#include "profile/layout_result.h"
#include "profile/layout_rules.h"
#include "profile/type_desc.h"

namespace cdi::core { class DiagnosticSink; }

namespace cdi::profile {

class ILayoutStrategy {
public:
    virtual ~ILayoutStrategy() = default;

    // The identity a profile selects this strategy by.
    [[nodiscard]] virtual LayoutStrategyId id() const noexcept = 0;
    [[nodiscard]] virtual std::string_view name() const noexcept = 0;

    // Compute the layout of `type` under `abi` and `rules`.
    //
    // `diags` may be null (callers that only want the numbers). If non-null, an
    // un-layoutable record raises a Semantic-category diagnostic there.
    //
    // POSTCONDITION: result.valid == true  ==>  size/align/offsets are trustworthy.
    //                result.valid == false ==>  a diagnostic was raised (if diags != null)
    //                                           and the numbers must be ignored.
    [[nodiscard]] virtual LayoutResult compute(const TypeDesc&         type,
                                               const ResolvedAbiModel& abi,
                                               const LayoutRules&      rules,
                                               core::DiagnosticSink*   diags) const = 0;
};

}  // namespace cdi::profile
