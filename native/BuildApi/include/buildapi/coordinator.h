// buildapi/coordinator.h - multi-environment / multi-project orchestration (M4, Stage 3 Wave 1).
//
// The EnvironmentCoordinator SCHEDULES BuildSession operations across many environments/projects. It NEVER
// builds, NEVER dispatches, NEVER owns a cache or a compiler - it only calls BuildSession::run /
// run_selection sequentially and aggregates the (Product-safe) results. Each environment gets its OWN
// BuildSession (its own cache); caches are never shared; there is no global cache. Execution semantics are
// identical to Stage 2 - the coordinator changes coordination, not execution.
//
// Product-safe: product/api/core types only. No engine types, no BuildArtifact, no DispatchMap.
//
// DEPENDENCIES  buildapi/build_session.h + std.

#pragma once

#include "buildapi/build_session.h"

#include <algorithm>
#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace cdi::api {

// One environment to orchestrate. Non-owning views over the caller's environment + suite; the coordinator
// opens/owns the BuildSession (and its cache) during a run.
struct EnvironmentEntry {
    std::string                     name;
    const product::TestEnvironment* environment = nullptr;   // non-owning (caller owns)
    const TestSuite*                suite = nullptr;          // non-owning (caller owns)
    std::string                     toolchain_profile;        // "host-msvc" / "gcc-host" / ...
    std::string                     work_root;
    std::string                     history_path;             // optional (per-environment history)
};

struct EnvironmentGroup { std::string name; std::vector<EnvironmentEntry> environments; };
struct ProjectGroup     { std::string name; std::vector<EnvironmentGroup> groups; };

// Filters (empty => include everything).
struct EnvironmentSelection {
    std::vector<std::string> names;
    [[nodiscard]] bool includes(std::string_view n) const {
        return names.empty() || std::find(names.begin(), names.end(), n) != names.end();
    }
};
struct ProjectSelection {
    std::vector<std::string> group_names;
    [[nodiscard]] bool includes(std::string_view n) const {
        return group_names.empty() || std::find(group_names.begin(), group_names.end(), n) != group_names.end();
    }
};

// One scheduled step: run an environment, either all its tests or a subset by identity.
struct PlanStep {
    EnvironmentEntry     environment;
    bool                 run_all = true;
    std::vector<TestId>  selection;   // used when !run_all
};
struct ExecutionPlan { std::vector<PlanStep> steps; };

// The per-environment result (its Product-safe SessionReport + a reference to its history location).
struct EnvironmentResult {
    std::string   name;
    std::string   history_path;   // reference (the session owns the actual history)
    SessionReport report;
};

// The read-only aggregate across all executed environments. Derived; owns no execution state.
struct AggregateReport {
    std::vector<EnvironmentResult> environments;

    [[nodiscard]] std::size_t environment_count() const noexcept { return environments.size(); }
    [[nodiscard]] std::size_t built_environments() const noexcept {
        std::size_t n = 0; for (const auto& e : environments) if (e.report.built) ++n; return n;
    }
    [[nodiscard]] std::size_t failed_builds() const noexcept {
        std::size_t n = 0; for (const auto& e : environments) if (!e.report.built) ++n; return n;
    }
    [[nodiscard]] std::size_t total_tests() const noexcept {
        std::size_t n = 0; for (const auto& e : environments) n += e.report.results.size(); return n;
    }
    [[nodiscard]] std::size_t passed() const noexcept {
        std::size_t n = 0; for (const auto& e : environments) n += e.report.passed(); return n;
    }
    [[nodiscard]] std::size_t failed() const noexcept { return total_tests() - passed(); }
    [[nodiscard]] long long combined_duration_ms() const noexcept {
        long long ms = 0;
        for (const auto& e : environments) for (const auto& r : e.report.results) ms += r.duration_ms;
        return ms;
    }
    [[nodiscard]] std::vector<TestResult> combined_failures() const {
        std::vector<TestResult> out;
        for (const auto& e : environments) for (const auto& r : e.report.results) if (!r.passed) out.push_back(r);
        return out;
    }
    [[nodiscard]] std::vector<std::string> history_references() const {
        std::vector<std::string> refs;
        for (const auto& e : environments) refs.push_back(e.history_path.empty() ? e.name : e.history_path);
        return refs;
    }
};

class EnvironmentCoordinator {
public:
    // ---- planning (pure; no execution) ----
    [[nodiscard]] static ExecutionPlan plan_environment_group(const EnvironmentGroup& group,
                                                              const EnvironmentSelection& sel = {});
    [[nodiscard]] static ExecutionPlan plan_project_group(const ProjectGroup& project,
                                                          const ProjectSelection& psel = {},
                                                          const EnvironmentSelection& esel = {});
    // Preview: a read-only description of what a plan would run (no execution).
    [[nodiscard]] static std::vector<std::string> preview_plan(const ExecutionPlan& plan);

    // ---- scheduling (SEQUENTIAL; delegates every build/run to BuildSession) ----
    [[nodiscard]] AggregateReport run_execution_plan(const ExecutionPlan& plan,
                                                     const core::CancellationToken& cancel = {},
                                                     const ProgressCallback& progress = {});
    [[nodiscard]] AggregateReport run_environment_group(const EnvironmentGroup& group,
                                                        const EnvironmentSelection& sel = {},
                                                        const core::CancellationToken& cancel = {},
                                                        const ProgressCallback& progress = {});
    [[nodiscard]] AggregateReport run_project_group(const ProjectGroup& project,
                                                    const ProjectSelection& psel = {},
                                                    const EnvironmentSelection& esel = {},
                                                    const core::CancellationToken& cancel = {},
                                                    const ProgressCallback& progress = {});

    // ---- aggregation (read-only) ----
    [[nodiscard]] static AggregateReport aggregate(std::vector<EnvironmentResult> results);
};

}  // namespace cdi::api
