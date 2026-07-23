// testmodel/oracle_engine.h - Oracle & Verification Engine (M11).
//
// PURPOSE
//   Give tests EXPECTED results and check ACTUAL against them.
//     - Golden (record/replay): run once, capture actuals into each TestCase's OracleSpec.
//     - User / Specification: expected values a human supplies (helpers set them).
//     - Verify: run, compare actual vs expected, record an ExecutionRecord into TestCase.history,
//       and flag regressions.
//
// REGRESSION ORACLE != CORRECTNESS ORACLE
//   A GOLDEN oracle records whatever the CURRENT code produced. It catches CHANGES (regressions),
//   NOT specification violations - it assumes the code was correct when recorded. A USER /
//   SPECIFICATION oracle (human-provided expected values) is a correctness oracle. The engine
//   tracks which, via OracleSpec::Kind, and never conflates the two.
//
// DEPENDENCIES  testmodel/{test_case, renderer, execution_backend}. Backend-independent (M10b).

#pragma once

#include "testmodel/execution_backend.h"
#include "testmodel/test_case.h"

#include <string>
#include <vector>

namespace cdi::testmodel {

struct VerificationReport {
    bool        ran = false;
    int         total = 0;
    int         passed = 0;
    int         failed = 0;
    int         regressions = 0;    // failing tests that HAD a golden/user baseline
    std::string run_id;             // deterministic label for this verification run
    // Why the run ended as it did, verbatim from the backend (build failure, timeout, crash,
    // symbols recovered at link time, ...). Transient diagnosis, never persisted. Without it a
    // caller can only say "did not run" while the backend knew precisely what happened.
    std::string detail;
    std::string status;             // backend ExecStatus label ("ok", "crash", "timeout", ...)
    std::vector<std::pair<std::string, ExecutionRecord::Result>> results;   // per test

    // The harness's raw stdout.
    //
    // Retained because it carries more than pass/fail: the coverage runtime emits "CDI_COV <test>
    // <id>" lines here, and those are the ONLY record of which probes fired. Discarding the text
    // meant coverage could be instrumented and executed but never measured - the numbers existed
    // for the duration of one function call and were then thrown away.
    //
    // Transient, like `detail`: never persisted, and not part of any oracle decision.
    std::string stdout_text;
};

class OracleEngine {
public:
    OracleEngine(IExecutionBackend& backend, std::string compat_header, std::string runtime_header)
        : backend_(backend), compat_(std::move(compat_header)), runtime_(std::move(runtime_header)) {}

    // Record a GOLDEN baseline: run the project, capture per-test actual return / stub call
    // counts / global post-state into each TestCase's OracleSpec (kind = Golden). Returns false
    // if the harness could not run.
    [[nodiscard]] bool record_golden(TestProject& project);

    // Set a USER/SPECIFICATION expected return for one case (a correctness oracle).
    static void set_user_return(TestCase& tc, long long expected, bool specification = false);

    // Verify: run with expected values asserted, compare, append an ExecutionRecord to each
    // TestCase.history, set last_result, and flag regressions.
    [[nodiscard]] VerificationReport verify(TestProject& project, const std::string& run_id = "run");

private:
    IExecutionBackend& backend_;
    std::string        compat_;
    std::string        runtime_;
};

}  // namespace cdi::testmodel
