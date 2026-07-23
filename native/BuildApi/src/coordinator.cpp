// buildapi/src/coordinator.cpp - the sequential multi-environment scheduler (M4, Stage 3 Wave 1).
//
// Schedules BuildSession operations; it does not build or dispatch itself. One BuildSession per environment
// (its own cache) is opened lazily and REUSED across steps for the same environment (build once, run many)
// - caches are never shared across environments and there is no global cache. Sequential only.

#include "buildapi/coordinator.h"

#include <utility>

namespace cdi::api {

ExecutionPlan EnvironmentCoordinator::plan_environment_group(const EnvironmentGroup& group,
                                                             const EnvironmentSelection& sel) {
    ExecutionPlan plan;
    for (const EnvironmentEntry& e : group.environments)
        if (sel.includes(e.name)) plan.steps.push_back(PlanStep{e, /*run_all=*/true, {}});
    return plan;
}

ExecutionPlan EnvironmentCoordinator::plan_project_group(const ProjectGroup& project,
                                                         const ProjectSelection& psel,
                                                         const EnvironmentSelection& esel) {
    ExecutionPlan plan;
    for (const EnvironmentGroup& g : project.groups) {
        if (!psel.includes(g.name)) continue;
        for (const EnvironmentEntry& e : g.environments)
            if (esel.includes(e.name)) plan.steps.push_back(PlanStep{e, /*run_all=*/true, {}});
    }
    return plan;
}

std::vector<std::string> EnvironmentCoordinator::preview_plan(const ExecutionPlan& plan) {
    std::vector<std::string> out;
    for (const PlanStep& s : plan.steps) {
        if (s.run_all) out.push_back(s.environment.name + ": run all");
        else           out.push_back(s.environment.name + ": run " + std::to_string(s.selection.size()) + " selected");
    }
    return out;
}

AggregateReport EnvironmentCoordinator::run_execution_plan(const ExecutionPlan& plan,
                                                           const core::CancellationToken& cancel,
                                                           const ProgressCallback& progress) {
    AggregateReport agg;
    // Per-environment sessions: opened on first use, REUSED across steps (each owns its cache). Local to
    // this run => no global cache; dropped (caches freed) when the run returns.
    std::map<std::string, BuildSession> sessions;

    for (const PlanStep& step : plan.steps) {
        if (cancel.is_cancelled()) break;   // cooperative: stop scheduling further environments
        const EnvironmentEntry& e = step.environment;

        BuildSession* session = nullptr;
        if (auto it = sessions.find(e.name); it != sessions.end()) {
            session = &it->second;   // reuse -> build cache hit for an already-built environment
        } else {
            core::Result<BuildSession> opened =
                BuildSession::open(e.toolchain_profile, e.work_root, e.history_path);
            if (!opened) {           // toolchain unavailable -> a build-failed environment result (honest)
                SessionReport r;
                r.built = false; r.failure_stage = "config";
                r.failure_message = "toolchain '" + e.toolchain_profile + "' unavailable for environment " + e.name;
                agg.environments.push_back(EnvironmentResult{e.name, e.history_path, std::move(r)});
                continue;
            }
            auto ins = sessions.emplace(e.name, std::move(opened).value());
            session = &ins.first->second;
        }

        SessionReport rep = step.run_all
            ? session->run(*e.environment, *e.suite, cancel, progress)
            : session->run_selection(*e.environment, *e.suite, step.selection, cancel, progress);
        agg.environments.push_back(EnvironmentResult{e.name, e.history_path, std::move(rep)});
    }
    return agg;
}

AggregateReport EnvironmentCoordinator::run_environment_group(const EnvironmentGroup& group,
                                                              const EnvironmentSelection& sel,
                                                              const core::CancellationToken& cancel,
                                                              const ProgressCallback& progress) {
    return run_execution_plan(plan_environment_group(group, sel), cancel, progress);
}

AggregateReport EnvironmentCoordinator::run_project_group(const ProjectGroup& project,
                                                          const ProjectSelection& psel,
                                                          const EnvironmentSelection& esel,
                                                          const core::CancellationToken& cancel,
                                                          const ProgressCallback& progress) {
    return run_execution_plan(plan_project_group(project, psel, esel), cancel, progress);
}

AggregateReport EnvironmentCoordinator::aggregate(std::vector<EnvironmentResult> results) {
    AggregateReport agg;
    agg.environments = std::move(results);
    return agg;
}

}  // namespace cdi::api
