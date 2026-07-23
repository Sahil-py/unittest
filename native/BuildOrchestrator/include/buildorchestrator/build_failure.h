// buildorchestrator/build_failure.h - the build-error payload (P3 Stage 2, S2.0).
//
// This IS the "BuildError" concept - there is deliberately NO separate BuildError type (Interface Review
// I-1). Execution errors are NOT here; they are TestOutcome.status. Carried in core::Result and in
// RunReport.build_status.
//
// DEPENDENCIES  std only (leaf).

#pragma once

#include <string>

namespace cdi::build {

// Immutable value describing a build failure and where it occurred.
struct BuildFailure {
    enum class Stage { Config, Render, Compile, Link };

    Stage       stage = Stage::Config;   // Config reuses the Stage-1 CDI-CONFIG-0013 meaning
    std::string message;                 // human-readable summary
    std::string log;                     // render/compile log (may be empty)

    bool operator==(const BuildFailure&) const = default;

    [[nodiscard]] const char* stage_name() const noexcept {
        switch (stage) {
            case Stage::Config:  return "config";
            case Stage::Render:  return "render";
            case Stage::Compile: return "compile";
            case Stage::Link:    return "link";
        }
        return "config";
    }
};

}  // namespace cdi::build
