// buildapi/build_session.h - the Product-facing Build/Run API (M1, Stage 3 Wave 1).
//
// The FIRST stable integration layer Product consumes. A BuildSession owns one testing session's derived
// state (build cache, resolved toolchain, compiler, work dir) and composes the completed Build Orchestrator
// (Stage 2) behind an opaque boundary. It exposes NO engine/orchestrator types: only Product types
// (TestEnvironment), api types (TestSuite, SessionReport, ProgressEvent) and Core (CancellationToken,
// Result). Product -> Public API -> Build Orchestrator -> Engine; the Engine is never modified.
//
// DEPENDENCIES  api DTOs + product/test_environment.h + core (cancellation, expected). No engine header.

#pragma once

#include "buildapi/progress.h"
#include "buildapi/session_report.h"
#include "buildapi/test_suite.h"

#include "history/history_store.h"

#include "product/test_environment.h"

#include "core/cancellation.h"
#include "core/expected.h"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace cdi::api {

// Product-safe test identity for selective runs (mirrors the orchestrator's stable identity as strings).
struct TestId {
    std::string source_unit;
    std::string function;
    std::string name;
};

// One Product testing session. Non-copyable (owns derived state); the cache lifetime == the session.
class BuildSession {
public:
    // Open a session for a toolchain profile ("host-msvc" / "gcc-host" / ...). Fails if it does not resolve
    // on this machine (NotFound) or the name is unknown (Unsupported) - never invents a toolchain. When
    // `history_path` is non-empty, existing history is loaded and every operation is appended and saved.
    [[nodiscard]] static core::Result<BuildSession> open(std::string_view toolchain_profile,
                                                         std::string_view work_root,
                                                         std::string_view history_path = {});

    ~BuildSession();
    BuildSession(BuildSession&&) noexcept;
    BuildSession& operator=(BuildSession&&) noexcept;
    BuildSession(const BuildSession&) = delete;
    BuildSession& operator=(const BuildSession&) = delete;

    // Build every UUT harness for the environment (cached). No execution.
    [[nodiscard]] SessionReport build(const product::TestEnvironment& env, const TestSuite& suite,
                                      const core::CancellationToken& cancel = {},
                                      const ProgressCallback& progress = {});

    // Build (cached) then run ALL tests. (BuildAndRun / RunEnvironment.)
    [[nodiscard]] SessionReport run(const product::TestEnvironment& env, const TestSuite& suite,
                                    const core::CancellationToken& cancel = {},
                                    const ProgressCallback& progress = {});

    // Build (cached) then run only the given identities.
    [[nodiscard]] SessionReport run_selection(const product::TestEnvironment& env, const TestSuite& suite,
                                              const std::vector<TestId>& ids,
                                              const core::CancellationToken& cancel = {},
                                              const ProgressCallback& progress = {});

    // Read-only history of this session's operations (and any loaded from history_path). Derived metadata;
    // it never influences execution.
    [[nodiscard]] const history::HistoryStore& history() const noexcept;

private:
    BuildSession();
    // Append + persist a SessionRecord for a completed operation (History is derived; this is the ONE
    // place execution results become history). Never alters `report`.
    void record_session(const SessionReport& report, const product::TestEnvironment& env, bool build_reused);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace cdi::api
