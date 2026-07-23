// buildorchestrator/build_artifact_handle.h - a safe reference to a cached artifact (P3 Stage 2, S2.0).
//
// Hands a built artifact to execution without transferring ownership or risking a dangling pointer: shared
// ownership of an IMMUTABLE object. Minted by the S2.4 cache; copyable + movable (cheap); safe to copy
// across threads (shared_ptr to immutable data).
//
// DEPENDENCIES  build_artifact.h + <memory>.

#pragma once

#include "buildorchestrator/build_artifact.h"

#include <memory>

namespace cdi::build {

struct BuildArtifactHandle {
    std::shared_ptr<const BuildArtifact> artifact;

    [[nodiscard]] bool valid() const noexcept { return static_cast<bool>(artifact); }

    // Precondition: valid().
    [[nodiscard]] const BuildArtifact& get() const noexcept { return *artifact; }
};

}  // namespace cdi::build
