// cbt/selection.h - Change-Based Testing outputs (M3, Stage 3 Wave 1).
//
// The result types of the pure selection function. Product-safe: no engine types. A TestSelection is fed to
// BuildSession::run_selection - CBT itself never executes.
//
// DEPENDENCIES  cbt/change_set.h + std.

#pragma once

#include "cbt/change_set.h"

#include <string>
#include <vector>

namespace cdi::cbt {

// The selection strategies. Composable (a selection is the union of one or more strategies).
enum class Strategy {
    RunAll, RunChanged, RunImpacted, RunFailedLastTime, RunNeverExecuted,
    RunByIdentity, RunBySourceUnit, RunByFunction, RunCustom
};

// Policies configure which strategies (and always-run sets) combine. Policies never execute tests.
enum class Policy { Conservative, Balanced, Aggressive, AlwaysRunSmoke, AlwaysRunCritical };

// Why one test was selected: the strategy that chose it, a human detail, and a dependency chain (impact).
struct SelectionReason {
    TestKey                  key;
    std::string              strategy;
    std::string              detail;
    std::vector<std::string> chain;   // dependency chain for impact-based selection (may be empty)
};

// The selection: what runs and what is skipped (both sorted, deterministic).
struct TestSelection {
    std::vector<TestKey> selected;
    std::vector<TestKey> skipped;
    [[nodiscard]] bool selects_all(std::size_t universe_size) const noexcept {
        return selected.size() == universe_size && skipped.empty();
    }
};

// The full report: selection + per-test reasons + the strategy/policy used.
struct SelectionReport {
    TestSelection                selection;
    std::vector<SelectionReason> reasons;
    std::string                  strategy_used;
    std::string                  policy_used;
};

[[nodiscard]] inline const char* to_string(Strategy s) noexcept {
    switch (s) {
        case Strategy::RunAll:            return "RunAll";
        case Strategy::RunChanged:        return "RunChanged";
        case Strategy::RunImpacted:       return "RunImpacted";
        case Strategy::RunFailedLastTime: return "RunFailedLastTime";
        case Strategy::RunNeverExecuted:  return "RunNeverExecuted";
        case Strategy::RunByIdentity:     return "RunByIdentity";
        case Strategy::RunBySourceUnit:   return "RunBySourceUnit";
        case Strategy::RunByFunction:     return "RunByFunction";
        case Strategy::RunCustom:         return "RunCustom";
    }
    return "RunAll";
}

[[nodiscard]] inline const char* to_string(Policy p) noexcept {
    switch (p) {
        case Policy::Conservative:      return "Conservative";
        case Policy::Balanced:          return "Balanced";
        case Policy::Aggressive:        return "Aggressive";
        case Policy::AlwaysRunSmoke:    return "AlwaysRunSmoke";
        case Policy::AlwaysRunCritical: return "AlwaysRunCritical";
    }
    return "Balanced";
}

}  // namespace cdi::cbt
