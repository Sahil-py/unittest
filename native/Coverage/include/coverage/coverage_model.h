// coverage/coverage_model.h - the coverage plan + results (M13).
//
// PURPOSE
//   Describe the coverage POINTS the instrumentor placed in a CUT, and hold the per-test and
//   aggregate coverage measured after execution. Compiler-independent: points are source
//   locations, and the probes are plain C (they survive TASKING `ctc`).
//
// GRANULARITY
//   - Statement: a probe before a block-item statement.
//   - Decision : a control-flow condition, split into a TRUE id and a FALSE id (both must fire
//                for the decision to be covered). Branch coverage is decision-outcome coverage.
//   - Condition: an atomic boolean operand of a compound decision (TRUE + FALSE ids). Full
//                MC/DC independence is the documented next increment.
//
// DEPENDENCIES  Standard library only.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace cdi::coverage {

enum class PointKind : std::uint8_t { Statement, DecisionTrue, DecisionFalse, ConditionTrue, ConditionFalse, Case };
[[nodiscard]] const char* to_string(PointKind k) noexcept;

struct CoveragePoint {
    std::uint32_t id = 0;
    PointKind     kind = PointKind::Statement;
    std::uint32_t line = 0;
    std::string   text;   // short human description
};

struct DecisionPoint {
    std::uint32_t true_id = 0; std::uint32_t false_id = 0; std::uint32_t line = 0;
    std::string   condition;   // the condition source text, e.g. "speed > 100" (for M14 expansion)
};
struct ConditionPoint { std::uint32_t true_id = 0; std::uint32_t false_id = 0; std::uint32_t line = 0; };

// The instrumentation plan for one CUT: every probe placed, and the decision/condition pairings.
struct CoveragePlan {
    std::vector<CoveragePoint>  points;
    std::vector<DecisionPoint>  decisions;
    std::vector<ConditionPoint> conditions;
    std::uint32_t               next_id = 0;

    std::uint32_t alloc() { return next_id++; }
    [[nodiscard]] std::size_t statement_count() const {
        std::size_t n = 0; for (auto& p : points) if (p.kind == PointKind::Statement || p.kind == PointKind::Case) ++n; return n;
    }
};

// Aggregate coverage summary over a set of fired point ids.
struct CoverageSummary {
    std::size_t statements = 0, statements_hit = 0;
    std::size_t decisions = 0, decisions_hit = 0;    // both outcomes observed
    std::size_t branches = 0, branches_hit = 0;      // individual decision outcomes + cases
    std::size_t conditions = 0, conditions_hit = 0;  // both outcomes observed

    [[nodiscard]] double statement_pct() const { return statements ? 100.0*(double)statements_hit/(double)statements : 100.0; }
    [[nodiscard]] double decision_pct()  const { return decisions  ? 100.0*(double)decisions_hit /(double)decisions  : 100.0; }
    [[nodiscard]] double branch_pct()    const { return branches   ? 100.0*(double)branches_hit  /(double)branches   : 100.0; }
    [[nodiscard]] double condition_pct() const { return conditions ? 100.0*(double)conditions_hit/(double)conditions : 100.0; }
};

}  // namespace cdi::coverage
