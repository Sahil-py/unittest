// product/coverage_config.h - per-environment coverage configuration (P2 Stage B).
//
// WHAT THIS IS
//   The PORTABLE, PERSISTED specification of what an environment measures: the coverage KIND (selected
//   from the kinds the engine's M13 coverage already supports) and optional instrumentation exclusions.
//   USER INTENT ONLY - no coverage data, no reports, no instrumentation state.
//
// WHAT IT IS NOT
//   This header SELECTS among existing coverage kinds; it introduces NO new coverage algorithm and
//   persists NO derived coverage output. Instrumentation and coverage collection are P3.
//
// WHY strings for `kind`
//   Same forward-compat choice as UnitRole / StubState / compiler profile: an unknown future value
//   round-trips and is flagged by validation rather than dropped.
//
// DEPENDENCIES  Standard library only. (Product depends on Core; this header needs nothing beyond std.)

#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace cdi::product {

// The coverage kinds M13 supports (P2 Functional Spec 3). Selection only - no new kind is defined here.
inline constexpr std::string_view kCoverageNone            = "None";
inline constexpr std::string_view kCoverageStatement       = "Statement";
inline constexpr std::string_view kCoverageBranch          = "Branch";
inline constexpr std::string_view kCoverageDecision        = "Decision";
inline constexpr std::string_view kCoverageCondition       = "Condition";
inline constexpr std::string_view kCoverageMCDC            = "MC-DC";
inline constexpr std::string_view kCoverageStatementBranch = "Statement+Branch";
inline constexpr std::string_view kCoverageStatementMCDC   = "Statement+MC-DC";

// The default when no coverage is chosen.
inline constexpr std::string_view kDefaultCoverageKind = kCoverageNone;

// True iff `kind` is one of the defined coverage kinds.
[[nodiscard]] inline bool is_valid_coverage_kind(std::string_view kind) noexcept {
    return kind == kCoverageNone || kind == kCoverageStatement || kind == kCoverageBranch
        || kind == kCoverageDecision || kind == kCoverageCondition || kind == kCoverageMCDC
        || kind == kCoverageStatementBranch || kind == kCoverageStatementMCDC;
}

// Per-environment measurement specification. Portable intent; default = no coverage ("None").
struct CoverageConfiguration {
    std::string kind = "None";               // one of the coverage kinds; default "None"
    std::vector<std::string> exclusions;     // file/region patterns excluded from instrumentation

    bool operator==(const CoverageConfiguration&) const = default;
};

}  // namespace cdi::product
