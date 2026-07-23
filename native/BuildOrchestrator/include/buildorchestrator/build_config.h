// buildorchestrator/build_config.h - CompilerConfiguration -> BackendConfig translation (P3 Stage 1).
//
// Translates Product build INTENT into the Engine's machine-local build config, resolving the profile
// (compiler_profile.h). This is the CDI-CONFIG-0013 HARDENING POINT: an empty or unresolvable compiler
// profile is a BUILD ERROR here, inside the Orchestrator ONLY - Product validation still emits 0013 as a
// Warning, unchanged. BackendConfig is NOT modified (constraint). Toolchain paths stay machine-local and
// derived; Product persists only the profile name.
//
// STAGE 1 SCOPE NOTE. The target MODEL (word sizes / dialect) is carried by Product but NOT yet
// translated to compiler flags here - that mapping is compiler-family-specific and is Stage 2. Stage 1
// maps the profile (-> compiler_path / vcvars) and the per-environment flags (-> extra_flags).

#pragma once

#include "buildorchestrator/compiler_profile.h"

#include "product/compiler_config.h"          // cdi::product::CompilerConfiguration (intent)
#include "execution/execution_config.h"       // cdi::execution::BackendConfig (engine build config)

#include "core/expected.h"

#include <string>
#include <string_view>
#include <utility>

namespace cdi::build {

// Assemble a BackendConfig from an already-resolved toolchain + the Product compiler config. PURE - no
// probing, deterministic. The resolved compiler_path / vcvars are DERIVED; Product holds only intent.
[[nodiscard]] inline cdi::execution::BackendConfig
assemble_backend_config(const ResolvedToolchain& rt,
                        const product::CompilerConfiguration& cc,
                        std::string working_dir) {
    cdi::execution::BackendConfig bc;
    bc.compiler_path = rt.compiler_path;   // resolved (machine-local, derived)
    bc.extra_flags   = cc.flags;           // per-environment flags (target-model -> flags is Stage 2)
    bc.vcvars_path   = rt.vcvars_path;      // MSVC only; else empty
    bc.working_dir   = std::move(working_dir);
    return bc;
}

// Resolve + assemble. HARDENING: an empty or unresolvable profile is a BUILD ERROR (never a silent
// build with an invented toolchain). Product validation is unchanged (0013 remains a Warning there).
[[nodiscard]] inline core::Result<cdi::execution::BackendConfig>
translate_build_config(const product::CompilerConfiguration& cc, std::string_view working_dir) {
    if (cc.profile.empty()) return core::Status::InvalidState;   // 0013 hardened to a build error
    core::Result<ResolvedToolchain> rt = resolve_profile(cc.profile);
    if (!rt) return rt.error();                                  // unresolvable -> build error
    return assemble_backend_config(rt.value(), cc, std::string(working_dir));
}

}  // namespace cdi::build
