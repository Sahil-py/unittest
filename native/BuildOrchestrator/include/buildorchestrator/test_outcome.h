// buildorchestrator/test_outcome.h - one test's result (P3 Stage 2, S2.0).
//
// The result of running one identity. REUSES the engine's ExecStatus (no parallel status enum - Interface
// Review I-1); execution errors are represented HERE via status, so there is no separate ExecutionError
// type. Folds toward TestCase.history later (Stage 2 returns it; persistence is a later concern).
//
// DEPENDENCIES  test_identity.h + testmodel/execution_backend.h (ExecStatus, std-only) + std.

#pragma once

#include "buildorchestrator/test_identity.h"

#include "testmodel/execution_backend.h"   // cdi::testmodel::ExecStatus

#include <string>

namespace cdi::build {

// Immutable value produced by S2.5, aggregated into RunReport.
struct TestOutcome {
    TestIdentity              identity;
    cdi::testmodel::ExecStatus status = cdi::testmodel::ExecStatus::Ok;   // reused engine enum
    bool                      passed = false;        // meaningful only when status == Ok
    long long                 duration_ms = 0;       // wall time, >= 0
    std::string               log;                   // per-test stdout/detail (may be empty)

    bool operator==(const TestOutcome&) const = default;
};

}  // namespace cdi::build
