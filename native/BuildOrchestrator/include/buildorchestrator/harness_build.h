// buildorchestrator/harness_build.h - render + compile -> BuildArtifact (P3 Stage 2, S2.3).
//
// The Harness Build pipeline: RenderRequest -> (render_suite with the env-level HeaderBundle) -> harness
// source -> IHarnessCompiler -> CompiledExe, assembled into a BuildArtifact (with the identity->index
// DispatchMap captured from render order). No cache (S2.4), no execution (S2.5), no facade (S2.6).
//
// build_harness returns Expected<BuildArtifact, BuildFailure>: it uses the frozen BuildFailure as the rich
// error type (the compiler's Result carries only a Status, so build_harness reads the on-disk compile.log
// to populate the failure). Distinct stages: Render (empty source), Config (toolchain unavailable),
// Compile (compilation failed).
//
// DEPENDENCIES  S2.0 build DTOs + render_request/header_bundle + harness_compiler + fs_util +
//               testmodel/renderer.h + execution/execution_config.h + core/expected.h.

#pragma once

#include "buildorchestrator/build_artifact.h"
#include "buildorchestrator/build_failure.h"
#include "buildorchestrator/build_signature.h"
#include "buildorchestrator/dispatch_map.h"
#include "buildorchestrator/fs_util.h"
#include "buildorchestrator/harness_compiler.h"
#include "buildorchestrator/header_bundle.h"
#include "buildorchestrator/render_request.h"

#include "testmodel/renderer.h"                 // cdi::testmodel::render_suite
#include "execution/execution_config.h"         // cdi::execution::BackendConfig

#include "core/expected.h"

#include <string>
#include <string_view>

namespace cdi::build {

// build_harness result: a built artifact, or a rich BuildFailure. (Uses the frozen contracts; the compiler
// seam still returns Result<CompiledExe> with a Status - build_harness upgrades that into a BuildFailure.)
using BuildOutcome = core::Expected<BuildArtifact, BuildFailure>;

// Render one RenderRequest into harness source using the env-level HeaderBundle (paired here, never stored
// in the request). Deterministic (render_suite is deterministic for a fixed project + headers).
[[nodiscard]] inline std::string render_harness(const RenderRequest& rr, const HeaderBundle& hb) {
    return cdi::testmodel::render_suite(*rr.project, hb.compat, hb.runtime);
}

// The identity->index dispatch map, captured from the harness's render order (== TestProject.cases order).
[[nodiscard]] inline DispatchMap dispatch_map_for(const cdi::testmodel::TestProject& p) {
    DispatchMap m;
    m.ordered.reserve(p.cases.size());
    for (const cdi::testmodel::TestCase& tc : p.cases)
        m.ordered.push_back(TestIdentity{p.source_unit, tc.cut, tc.name});
    return m;
}

// Render + compile one request into a BuildArtifact (or a BuildFailure). No cache; the signature is
// supplied by the caller (S2.2) and stamped into the artifact.
[[nodiscard]] inline BuildOutcome
build_harness(const RenderRequest& rr, const HeaderBundle& hb, IHarnessCompiler& compiler,
              const cdi::execution::BackendConfig& cfg, const BuildSignature& sig,
              std::string_view work_dir) {
    const std::string source = render_harness(rr, hb);
    if (source.empty())
        return BuildFailure{BuildFailure::Stage::Render, "harness render produced empty source", ""};

    core::Result<CompiledExe> ce = compiler.compile(source, cfg, work_dir);
    if (!ce) {
        const std::string log = detail::read_file(detail::backslash(std::string(work_dir) + "/compile.log"));
        const bool unavailable = (ce.error() == core::Status::NotFound);
        const BuildFailure::Stage stage = unavailable ? BuildFailure::Stage::Config
                                                       : BuildFailure::Stage::Compile;
        const std::string msg = (unavailable ? "toolchain unavailable: " : "compilation failed: ")
                              + compiler.id();
        return BuildFailure{stage, msg, log};
    }

    BuildArtifact art;
    art.signature      = sig;
    art.exe_path       = ce.value().exe_path;
    art.dispatch_map   = dispatch_map_for(*rr.project);
    art.work_dir       = std::string(work_dir);
    art.host_executes  = ce.value().host_executes;
    art.logs           = ce.value().compile_log;
    return art;
}

}  // namespace cdi::build
