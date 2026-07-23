// buildorchestrator/build_facade.h - the Build/Run facade (P3 Stage 2, S2.6).
//
// The single environment-level entry point that composes the whole Stage 2 pipeline:
//   assemble_render_requests (S2.1) -> make_header_bundle (S2.3) -> compute_build_signature (S2.2)
//   -> BuildCache.get_or_build/build_harness (S2.3/S2.4, per UUT) -> run_selection (S2.5, routed + aggregated).
// Thin by design: it ADDS no cache, execution, or signature behaviour - it only orchestrates the frozen
// primitives. A BuildError SHORT-CIRCUITS: the first failing UUT stops the wave; RunReport carries the
// BuildFailure and no outcomes.
//
// MULTI-UUT KEY: compute_build_signature is env-level, but each UUT renders a DISTINCT harness, so the
// per-artifact cache key folds the env code_hash with the UUT's source_unit (facade-level scoping of the
// SAME code axis - it does not change compute_build_signature or reach test data).
//
// DEPENDENCIES  S2.1-S2.5 headers + product/testmodel + core/hash + std. Product includes NONE of this.

#pragma once

#include "buildorchestrator/build_cache.h"
#include "buildorchestrator/build_signature.h"
#include "buildorchestrator/dispatch.h"
#include "buildorchestrator/harness_build.h"
#include "buildorchestrator/header_bundle_producer.h"
#include "buildorchestrator/render_assembly.h"
#include "buildorchestrator/run_report.h"
#include "buildorchestrator/signature_builder.h"

#include "product/coverage_config.h"      // kCoverageNone
#include "profile/compiler_profile.h"

#include "core/hash.h"

#include <algorithm>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cdi::build {

// The outcome of building every UUT harness for an environment. build_status set => the wave short-circuited.
struct EnvironmentBuildResult {
    std::optional<BuildFailure>       build_status;   // set on the FIRST failing UUT (short-circuit)
    std::vector<BuildArtifactHandle>  artifacts;      // one per UUT (empty if build_status set)
    std::vector<std::string>          diagnostics;    // surfaced unsupported-override notices
};

namespace detail {
[[nodiscard]] inline std::string safe_leaf(std::string_view s) {
    std::string r(s);
    for (char& c : r) if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) c = '_';
    return r;
}
[[nodiscard]] inline cdi::execution::BackendConfig
backend_config_of(const ResolvedToolchain& tc, const product::TestEnvironment& env) {
    cdi::execution::BackendConfig cfg;
    cfg.compiler_path = tc.compiler_path;
    cfg.vcvars_path   = tc.vcvars_path;
    cfg.extra_flags   = env.compiler.flags;
    return cfg;
}
}  // namespace detail

// Build every UUT harness for an environment (cached, per UUT). BuildError short-circuits.
[[nodiscard]] inline EnvironmentBuildResult
build_environment(const product::TestEnvironment& env,
                  std::span<const cdi::testmodel::TestProject> projects,
                  const cdi::profile::CompilerProfile& frontend_profile,
                  const ResolvedToolchain& toolchain,
                  IHarnessCompiler& compiler,
                  BuildCache& cache,
                  std::string_view work_root) {
    EnvironmentBuildResult result;

    core::Result<std::vector<RenderRequest>> reqs = assemble_render_requests(env, projects);
    if (!reqs) {   // ambiguous association is a build error (Config stage)
        result.build_status = BuildFailure{BuildFailure::Stage::Config,
                                           "environment/test-project association is ambiguous", ""};
        return result;
    }
    for (const RenderRequest& rr : reqs.value())
        for (const StubOverrideNotice& n : rr.unsupported)
            result.diagnostics.push_back("unsupported-override: " + n.function + " @ " + n.unit_path +
                                         " (" + n.requested + "; " + n.reason + ")");

    const bool coverage = (env.coverage.kind != product::kCoverageNone);
    const HeaderBundle hb = make_header_bundle(frontend_profile, coverage);
    const BuildSignature env_sig = compute_build_signature(env, toolchain);
    const cdi::execution::BackendConfig cfg = detail::backend_config_of(toolchain, env);

    for (const RenderRequest& rr : reqs.value()) {
        BuildSignature uut_sig = env_sig;   // per-UUT key: fold the env code hash with the UUT identity
        uut_sig.code_hash = core::hash_combine(env_sig.code_hash, core::hash_string(rr.source_unit()));
        // M6 Phase 0 (completes ADR-030): generation CAPABILITIES are CODE axis - toggling one changes the
        // generated harness, so it must invalidate the build. Runtime CONFIGURATION never enters this hash.
        if (rr.project->rich_stubs_enabled)
            uut_sig.code_hash = core::hash_combine(uut_sig.code_hash, core::hash_string("cap:rich_stubs"));
        if (rr.project->data_driven_config)
            uut_sig.code_hash = core::hash_combine(uut_sig.code_hash, core::hash_string("cap:data_driven"));
        const std::string work = std::string(work_root) + "/" + detail::safe_leaf(rr.source_unit());

        CacheResult handle = cache.get_or_build(uut_sig, [&]() -> BuildOutcome {
            return build_harness(rr, hb, compiler, cfg, uut_sig, work);
        });
        if (!handle) {                       // BuildError short-circuit: stop the wave
            result.build_status = handle.error();
            result.artifacts.clear();
            return result;
        }
        result.artifacts.push_back(handle.value());
    }
    return result;
}

// Run a Selection across an environment's already-built UUT artifacts, routing each identity to its owning
// UUT and aggregating. All -> every test of every UUT; One/Subset -> each identity to the artifact whose
// DispatchMap owns it (identities in no artifact are isolated as InvalidConfiguration).
[[nodiscard]] inline std::vector<TestOutcome>
run_environment_artifacts(const std::vector<BuildArtifactHandle>& artifacts,
                          const Selection& sel, const cdi::execution::BackendConfig& cfg) {
    std::vector<TestOutcome> outcomes;
    if (sel.matches_all()) {
        for (const BuildArtifactHandle& h : artifacts) {
            std::vector<TestOutcome> o = run_selection(h.get(), Selection::all(), cfg);
            outcomes.insert(outcomes.end(), o.begin(), o.end());
        }
        return outcomes;
    }
    std::vector<TestIdentity> seen;
    for (const TestIdentity& id : sel.ids) {
        if (std::find(seen.begin(), seen.end(), id) != seen.end()) continue;   // dedup across the env
        seen.push_back(id);
        const BuildArtifact* owner = nullptr;
        for (const BuildArtifactHandle& h : artifacts)
            if (h.get().dispatch_map.index_of(id).has_value()) { owner = &h.get(); break; }
        if (owner) {
            std::vector<TestOutcome> o = run_selection(*owner, Selection::one(id), cfg);
            outcomes.insert(outcomes.end(), o.begin(), o.end());
        } else {
            TestOutcome o; o.identity = id;
            o.status = cdi::testmodel::ExecStatus::InvalidConfiguration;
            o.log = "identity not found in any built UUT";
            outcomes.push_back(o);
        }
    }
    return outcomes;
}

// The top facade: build (cached) then run, aggregated into one RunReport. A BuildError short-circuits -
// the report carries the BuildFailure and no outcomes.
[[nodiscard]] inline RunReport
run_environment(const product::TestEnvironment& env,
                std::span<const cdi::testmodel::TestProject> projects,
                const cdi::profile::CompilerProfile& frontend_profile,
                const ResolvedToolchain& toolchain,
                IHarnessCompiler& compiler,
                BuildCache& cache,
                std::string_view work_root,
                const Selection& sel = Selection::all()) {
    RunReport report;
    report.signature = compute_build_signature(env, toolchain);

    EnvironmentBuildResult built =
        build_environment(env, projects, frontend_profile, toolchain, compiler, cache, work_root);
    if (built.build_status) {                 // BuildError short-circuit: no execution
        report.build_status = built.build_status;
        return report;
    }
    report.outcomes = run_environment_artifacts(built.artifacts, sel,
                                                detail::backend_config_of(toolchain, env));
    return report;
}

}  // namespace cdi::build
