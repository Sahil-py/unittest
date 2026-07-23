// expansion/expansion_engine.h - intelligent, coverage-driven test expansion (M14).
//
// PURPOSE
//   Given an initial TestCase set, its coverage evidence, the CFG/strategy, and an oracle,
//   generate ONLY additional tests that measurably increase verification value. For every
//   uncovered decision outcome it determines WHY it is uncovered and, when a parameter can
//   flip it, generates a justified test that closes exactly that gap. It never regenerates an
//   equivalent test. It iterates Generate -> Execute -> Measure until the coverage target is
//   reached or no new useful tests can be produced, and records the reason it stopped.
//
//   This is an ORCHESTRATOR over frozen modules (Strategy, TestModel, Coverage, a backend);
//   it introduces no new architectural layer.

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

namespace cdi::expansion {

// One test the engine added, with its justification (the M14 recording requirement).
struct AddedTest {
    std::string name;
    std::string requirement;        // which requirement/goal it satisfies
    std::string gap_closed;         // which coverage gap it closes
    std::string why_insufficient;   // why existing tests did not cover it
};

// An element left uncovered, and why.
struct UncoveredItem {
    std::string element;   // e.g. "decision 'speed > 100' (true)"
    std::string reason;    // e.g. "requires symbolic reasoning (non-parameter condition)"
    std::uint32_t line = 0;
};

struct ExpansionResult {
    bool                       ran = false;
    coverage::CoverageSummary  initial;
    coverage::CoverageSummary  final_;
    std::size_t                initial_tests = 0;
    std::size_t                added_tests = 0;
    std::size_t                duplicates_avoided = 0;
    int                        iterations = 0;
    std::string                stop_reason;
    std::vector<AddedTest>     added;
    std::vector<UncoveredItem> remaining;
};

class ExpansionEngine {
public:
    ExpansionEngine(semantic::SemanticModel& sema, analysis::ProgramModel& prog,
                    const profile::CompilerProfile* profile, testmodel::IExecutionBackend& backend)
        : sema_(sema), prog_(prog), profile_(profile), backend_(backend) {}

    // Expand tests for `cut`. `sm`/`file` identify the CUT source (for instrumentation line
    // numbers). `seed_minimal` starts from only the nominal (no-input) tests, to demonstrate
    // the loop recovering coverage; production callers pass the full strategy set.
    [[nodiscard]] ExpansionResult expand(const analysis::FunctionInfo& cut,
                                         std::string_view cut_source,
                                         const frontend::SourceManager& sm, core::FileId file,
                                         double target_pct = 100.0, int max_iterations = 8,
                                         bool seed_minimal = false);

    [[nodiscard]] testmodel::TestProject& project() { return project_; }

private:
    semantic::SemanticModel&        sema_;
    analysis::ProgramModel&         prog_;
    const profile::CompilerProfile* profile_;
    testmodel::IExecutionBackend&   backend_;
    testmodel::TestProject          project_;
};

}  // namespace cdi::expansion
