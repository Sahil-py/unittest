// buildorchestrator/compiled_exe.h - output of a compile step (P3 Stage 2, S2.0).
//
// The result of IHarnessCompiler::compile. Failure is conveyed by core::Result<CompiledExe> (error =
// BuildFailure), never by an empty path. Folded into a cached BuildArtifact by S2.3.
//
// DEPENDENCIES  std only (leaf).

#pragma once

#include <string>

namespace cdi::build {

// Immutable value: a successful compile output.
struct CompiledExe {
    std::string exe_path;       // built executable (host) or object (cross-target)
    std::string compile_log;    // toolchain output
    bool        host_executes = false;   // false for cross-gcc object-only builds

    bool operator==(const CompiledExe&) const = default;
};

}  // namespace cdi::build
