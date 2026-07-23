// buildorchestrator/dispatch.h - execution by TestIdentity (P3 Stage 2, S2.5).
//
// Runs one / a subset / all test cases against an ALREADY-BUILT executable. Identity is resolved ONLY
// through the artifact's DispatchMap (raw indices never escape this file). Execution NEVER rebuilds and
// NEVER touches the compiler or the cache - it invokes the compiled harness (`exe <index>`) via the
// engine's process primitive, one isolated process per test, and reuses the engine's ExecStatus +
// summary parser (no new execution status enum).
//
// SCOPE (S2.5): dispatch + execute. NO facade, NO Product APIs, NO cache, NO multi-environment (S2.6).
//
// DEPENDENCIES  S2.0 build DTOs + selection/run_report + fs_util + testmodel proc/execution_backend +
//               execution_config.h + std.

#pragma once

#include "buildorchestrator/build_artifact.h"
#include "buildorchestrator/fs_util.h"
#include "buildorchestrator/run_report.h"
#include "buildorchestrator/selection.h"
#include "buildorchestrator/test_outcome.h"

#include "testmodel/execution_backend.h"    // cdi::testmodel::ExecStatus / ExecutionResult / parse_test_summary
#include "testmodel/proc.h"                  // cdi::testmodel::run_process_timeout
#include "execution/execution_config.h"      // cdi::execution::BackendConfig

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace cdi::build {

namespace detail {

struct DispatchTarget { TestIdentity id; std::optional<int> index; };

// Resolve a Selection to (identity, index) targets THROUGH THE DISPATCH MAP. All -> every case in render
// order; One/Subset -> each UNIQUE identity mapped via index_of (duplicates are collapsed; an unknown
// identity yields a target with no index, handled as an isolated error by the caller).
[[nodiscard]] inline std::vector<DispatchTarget> resolve_targets(const DispatchMap& m, const Selection& sel) {
    std::vector<DispatchTarget> targets;
    if (sel.matches_all()) {
        for (std::size_t i = 0; i < m.size(); ++i)
            targets.push_back(DispatchTarget{m.at(static_cast<int>(i)), static_cast<int>(i)});
        return targets;
    }
    std::vector<TestIdentity> seen;
    for (const TestIdentity& id : sel.ids) {
        if (std::find(seen.begin(), seen.end(), id) != seen.end()) continue;   // duplicate -> collapsed
        seen.push_back(id);
        targets.push_back(DispatchTarget{id, m.index_of(id)});
    }
    return targets;
}

// Run ONE test index against the built exe, one isolated process. Reuses the engine's summary parser.
[[nodiscard]] inline TestOutcome
run_one_index(const BuildArtifact& art, int index, const TestIdentity& id,
              const cdi::execution::BackendConfig& cfg) {
    TestOutcome o;
    o.identity = id;
    if (!art.host_executes) {                     // cross-target artifact: built, but not host-runnable
        o.status = cdi::testmodel::ExecStatus::Unavailable;
        o.log = "artifact is build-only (cross-target); host execution needs a target/simulator backend";
        return o;
    }
    const std::string runlog = backslash(art.work_dir + "/run.log");
    const std::string cmd = "\"" + backslash(art.exe_path) + "\" " + std::to_string(index);
    bool timed_out = false;
    const auto t0 = std::chrono::steady_clock::now();
    cdi::testmodel::run_process_timeout(cmd, art.work_dir, runlog, cfg.per_test_timeout_ms, &timed_out);
    const auto t1 = std::chrono::steady_clock::now();
    o.duration_ms = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();

    if (timed_out) { o.status = cdi::testmodel::ExecStatus::Timeout; return o; }
    const std::string out = read_file(runlog);
    o.log = out;
    if (out.find("CDI_TESTS") == std::string::npos) {   // faulted before printing its summary
        o.status = cdi::testmodel::ExecStatus::Crash;
        return o;
    }
    cdi::testmodel::ExecutionResult er;
    cdi::testmodel::parse_test_summary(out, er);
    o.status = cdi::testmodel::ExecStatus::Ok;
    o.passed = (er.total_tests > 0 && er.passed_tests == er.total_tests);
    return o;
}

}  // namespace detail

// Run a Selection against a built artifact. One TestOutcome per resolved identity (unknown identities are
// isolated as InvalidConfiguration; the rest still run). NEVER rebuilds.
[[nodiscard]] inline std::vector<TestOutcome>
run_selection(const BuildArtifact& art, const Selection& sel, const cdi::execution::BackendConfig& cfg) {
    std::vector<TestOutcome> outcomes;
    for (const detail::DispatchTarget& t : detail::resolve_targets(art.dispatch_map, sel)) {
        if (!t.index.has_value()) {
            TestOutcome o;
            o.identity = t.id;
            o.status = cdi::testmodel::ExecStatus::InvalidConfiguration;
            o.log = "identity not found in dispatch map";
            outcomes.push_back(o);
        } else {
            outcomes.push_back(detail::run_one_index(art, *t.index, t.id, cfg));
        }
    }
    return outcomes;
}

// Aggregate a run into a RunReport (execution only: the artifact is already built, so build_status stays
// empty). This is NOT the S2.6 facade - it takes a BUILT artifact, never an environment.
[[nodiscard]] inline RunReport
execute_selection(const BuildArtifact& art, const Selection& sel, const cdi::execution::BackendConfig& cfg) {
    RunReport r;
    r.signature = art.signature;
    r.outcomes  = run_selection(art, sel, cfg);
    return r;
}

}  // namespace cdi::build
