// history/history_records.h - immutable test-run history records (M2, Stage 3 Wave 1).
//
// History is DERIVED metadata about executions that already happened - never an input to execution. These
// records contain NO engine types, NO BuildArtifact, NO BuildCache: only plain data (identities + statuses
// as text). Statuses reuse the engine's ExecStatus/BuildFailure vocabulary as strings (no new vocabulary).
//
// DEPENDENCIES  std only. (History is a Core-only, Product-safe capability - the build-enforced guarantee
// is History.vcxproj referencing Core ONLY.)

#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cdi::history {

// Bumped when the persisted history shape changes. Older documents load with defaults (forward-compatible).
inline constexpr int kSchemaVersion = 1;

// One test execution within a session.
struct RunRecord {
    std::string run_id;
    std::string source_unit;   // stable identity
    std::string function;
    std::string name;
    std::string status;        // ExecStatus text ("ok"/"crash"/"timeout"/"invalid-configuration"/...)
    bool        passed = false;
    long long   duration_ms = 0;
    std::string failure_reason;
    bool        build_reused = false;
    std::string timestamp;
    bool operator==(const RunRecord&) const = default;
};

// One session: a build(+run) invocation. Append-only.
struct SessionRecord {
    std::string session_id;
    std::string timestamp;
    std::string toolchain;
    std::string environment;
    std::string build_signature;   // code-axis hash summary (hex)
    long long   duration_ms = 0;
    bool        built = false;
    bool        cancelled = false;
    bool        build_reused = false;
    std::string build_status;      // "built" | "config" | "render" | "compile" | "link"
    std::string overall_result;    // "passed" | "failed" | "cancelled" | "build-failed" | "built"
    std::vector<RunRecord> runs;
    bool operator==(const SessionRecord&) const = default;
};

// Derived per-identity aggregate. A QUERY result (computed on demand), never persisted separately.
struct TestRecord {
    std::string source_unit;
    std::string function;
    std::string name;
    std::vector<RunRecord> history;   // executions across sessions, most recent last
    std::string last_status;
    std::size_t pass_count = 0;
    std::size_t fail_count = 0;
};

// Derived statistics over the stored sessions. Never duplicates source data - computed from it.
struct Statistics {
    std::size_t total_runs = 0;        // sessions
    std::size_t successful_runs = 0;   // built && !cancelled && all passed (or build-only success)
    std::size_t failed_runs = 0;       // some test failed, or the build failed
    std::size_t cancelled_runs = 0;
    long long   avg_duration_ms = 0;
    long long   best_duration_ms = 0;
    long long   worst_duration_ms = 0;
    std::string last_run;              // session_id of the most recent session
};

}  // namespace cdi::history
