// buildapi/session_report.h - Product-safe run results (M1, Stage 3 Wave 1).
//
// The RESULT surface Product consumes. It exposes NO engine/orchestrator types (no ExecStatus,
// BuildFailure, TestOutcome, BuildArtifact). Statuses are the engine's OWN vocabulary rendered as TEXT
// (reused via to_string, not a new enum) - so no engine type crosses the boundary and no parallel status
// vocabulary is introduced.
//
// DEPENDENCIES  std only (Product-safe).

#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cdi::api {

// One test's outcome, Product-safe. `status` is ExecStatus rendered as text ("ok"/"crash"/"timeout"/
// "unavailable"/"invalid-configuration"/...). No engine type is named here.
struct TestResult {
    std::string source_unit;
    std::string function;
    std::string name;
    std::string status;          // ExecStatus vocabulary, as text
    bool        passed = false;  // meaningful when status == "ok"
    long long   duration_ms = 0;
    std::string detail;          // per-test output / reason (may be empty)
};

// The aggregate of one build(+run). On a build failure `built` is false and failure_* describe it using the
// BuildFailure vocabulary as text ("config"/"render"/"compile"/"link"); results is then empty.
struct SessionReport {
    bool                     built = false;
    std::string              failure_stage;     // "" when built
    std::string              failure_message;
    std::string              failure_log;
    std::vector<TestResult>  results;
    std::vector<std::string> diagnostics;       // e.g. surfaced unsupported-override notices
    bool                     cancelled = false;  // a cancellation was observed during the run

    [[nodiscard]] std::size_t passed() const noexcept {
        std::size_t n = 0; for (const auto& r : results) if (r.passed) ++n; return n;
    }
};

}  // namespace cdi::api
