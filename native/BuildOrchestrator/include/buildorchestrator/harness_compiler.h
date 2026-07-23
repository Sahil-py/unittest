// buildorchestrator/harness_compiler.h - the compile seam (P3 Stage 2, S2.0).
//
// Hides toolchain specifics and is the extension point for a future engine build->handle API / data-driven
// harness: a new implementation satisfies the same signature and callers are unchanged. S2.0 defines ONLY
// the interface; the concrete MsvcHarnessCompiler / GccHarnessCompiler land in S2.3.
//
// The Orchestrator OWNS the engine include here (BackendConfig); Product includes none of it.
//
// DEPENDENCIES  compiled_exe.h + execution/execution_config.h (BackendConfig) + core/expected.h.

#pragma once

#include "buildorchestrator/compiled_exe.h"

#include "execution/execution_config.h"   // cdi::execution::BackendConfig

#include "core/expected.h"                 // core::Result

#include <string>
#include <string_view>

namespace cdi::build {

// A toolchain that compiles a single-file harness to an executable/object. Thread-confined (owns a work
// dir); the interface makes no concurrency guarantee. All failure via core::Result + BuildFailure.
class IHarnessCompiler {
public:
    virtual ~IHarnessCompiler() = default;

    // Compile `harness_source` in `work_dir` using `cfg`. Returns the built artifact or a BuildFailure.
    [[nodiscard]] virtual core::Result<CompiledExe> compile(const std::string& harness_source,
                                                            const cdi::execution::BackendConfig& cfg,
                                                            std::string_view work_dir) = 0;

    // Identifies the compiler in diagnostics ("msvc" / "gcc-host" / "gcc-cross").
    [[nodiscard]] virtual std::string id() const = 0;

protected:
    IHarnessCompiler() = default;
    IHarnessCompiler(const IHarnessCompiler&) = default;
    IHarnessCompiler& operator=(const IHarnessCompiler&) = default;
};

}  // namespace cdi::build
