// selection/selection_engine.h - Verification-Aware Test Selection & Minimization (M15).
//
// PURPOSE
//   Reduce a generated test suite while PRESERVING verification value - not merely reducing the
//   number of tests. A test is removed only when its verification value is fully covered by the
//   tests that remain. Every removed test records WHY; every retained test records why it was
//   kept.
//
// TWO-LAYER DECISION (the core idea)
//   1. VERIFICATION SCORE ranks tests across multiple dimensions (requirement importance, coverage
//      contribution, oracle strength, regression value, execution cost, duplicate behavioural
//      value). The score is a RANKING signal used to choose the best test for a given need and to
//      explain retention.
//   2. PRESERVATION INVARIANTS gate the keep/remove decision. Selection may never:
//        - drop a boundary / null / error-path test because another test reaches the same branch,
//        - reduce statement/decision/branch/condition coverage,
//        - leave any requirement without a linked test,
//        - drop an oracle kind/class that was represented,
//        - drop a concrete regression baseline (golden/user expected values).
//      The score only decides WHICH test fills a need; the invariants decide WHAT must be filled.
//
//   This is an ORCHESTRATOR over frozen modules (Strategy, TestModel, Coverage, a backend). It
//   introduces no new architectural layer and redesigns nothing. Mirrors M14 Expansion.

#pragma once

#include "analysis/program_model.h"
#include "coverage/coverage_model.h"
#include "frontend/source_manager.h"
#include "profile/compiler_profile.h"
#include "semantic/semantic_model.h"
#include "testmodel/execution_backend.h"
#include "testmodel/test_case.h"

#include <string>
#include <string_view>
#include <vector>

namespace cdi::selection {

// The multi-dimensional verification value of one TestCase. Each factor is in [0,1]; total() is a
// transparent weighted composite (cost and duplication subtract). Reported for every test so the
// selection is fully explainable.
struct VerificationScore {
    double requirement_importance = 0.0;  // how critical the linked requirement/category is
    double coverage_contribution  = 0.0;  // fraction of the suite's coverage this test carries
    double oracle_strength        = 0.0;  // correctness > regression baseline > weak/none
    double regression_value       = 0.0;  // carries a concrete baseline that detects change
    double execution_cost         = 0.0;  // relative cost (inputs + stubs); higher = costlier
    double duplicate_value        = 0.0;  // behavioural redundancy vs the rest of the suite

    [[nodiscard]] double total() const noexcept;
};

// A test that was removed, and the recorded justification.
struct RemovedTest {
    std::string       name;
    std::string       reason;
    VerificationScore score;
};

// A test that was kept, and why it had to stay.
struct RetainedTest {
    std::string       name;
    std::string       why_kept;
    VerificationScore score;
};

struct SelectionResult {
    bool        ran = false;
    std::size_t original_size = 0;
    std::size_t final_size = 0;

    coverage::CoverageSummary coverage_before;
    coverage::CoverageSummary coverage_after;

    std::size_t requirements_before = 0;   // distinct requirement links present
    std::size_t requirements_after = 0;
    std::vector<std::string> oracle_kinds_before;   // distinct oracle class/kind signatures
    std::vector<std::string> oracle_kinds_after;
    std::size_t regression_baselines_before = 0;    // tests carrying concrete expected values
    std::size_t regression_baselines_after = 0;

    // Preservation flags - all must be true for a valid minimization.
    bool coverage_preserved = false;
    bool requirements_preserved = false;
    bool oracle_preserved = false;
    bool regression_preserved = false;

    std::vector<RemovedTest>  removed;
    std::vector<RetainedTest> retained;
    std::string               stop_reason;   // human summary of the outcome
};

class SelectionEngine {
public:
    SelectionEngine(semantic::SemanticModel& sema, analysis::ProgramModel& prog,
                    const profile::CompilerProfile* profile, testmodel::IExecutionBackend& backend)
        : sema_(sema), prog_(prog), profile_(profile), backend_(backend) {}

    struct Options {
        // Categories that are NEVER removed on coverage-overlap grounds (robustness tests).
        bool protect_boundary = true;
        // Keep at least one test per distinct oracle class/kind.
        bool preserve_oracle_diversity = true;
        // Never drop a test carrying a concrete regression baseline unless an exact duplicate
        // (identical inputs AND identical expected values) is retained.
        bool preserve_regression = true;
    };

    // CORE. Minimize an already-instrumented project IN PLACE. Requirements:
    //   - project.coverage_enabled == true and cuts[0].source is instrumented,
    //   - `runtime` already includes the coverage runtime (as the caller rendered it),
    //   - `plan` is the CUT's coverage plan (for summarising before/after).
    // Measures per-test coverage via the backend, selects a verification-preserving subset,
    // rewrites project.cases to the retained set, and returns the full report.
    SelectionResult minimize(testmodel::TestProject& project, const coverage::CoveragePlan& plan,
                             const std::string& compat, const std::string& runtime,
                             const Options& opt = {});

    // CONVENIENCE (mirrors M14 ExpansionEngine::expand). Builds the full requirement-based strategy
    // suite for `cut`, instruments it, and minimizes. Leaves the retained project in project().
    SelectionResult minimize_for(const analysis::FunctionInfo& cut, std::string_view cut_source,
                                 const frontend::SourceManager& sm, core::FileId file,
                                 const Options& opt = {});

    [[nodiscard]] testmodel::TestProject& project() { return project_; }

private:
    semantic::SemanticModel&        sema_;
    analysis::ProgramModel&         prog_;
    const profile::CompilerProfile* profile_;
    testmodel::IExecutionBackend&   backend_;
    testmodel::TestProject          project_;
};

}  // namespace cdi::selection
