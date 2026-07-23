// buildorchestrator/build_artifact.h - the cached built harness (P3 Stage 2, S2.0).
//
// The compiled executable + everything needed to run it BY IDENTITY. Derived; one per environment; NEVER
// persisted. Produced by S2.3, OWNED by the S2.4 cache, handed out via BuildArtifactHandle. Immutable after
// construction, so it is shared as shared_ptr<const BuildArtifact>. Its identity IS its signature (no ==).
//
// DEPENDENCIES  build_signature.h + dispatch_map.h + std. MUST NOT include any test-data type.

#pragma once

#include "buildorchestrator/build_signature.h"
#include "buildorchestrator/dispatch_map.h"

#include <string>

namespace cdi::build {

struct BuildArtifact {
    BuildSignature signature;         // the code-axis key it was built for (matches the cache key)
    std::string    exe_path;          // built executable (host) or object (cross); exists at build time
    DispatchMap    dispatch_map;      // identity -> index for this exe (size == harness test count)
    std::string    work_dir;          // per-signature working dir (machine-local, derived)
    bool           host_executes = false;   // false => build-only (cross-target)
    std::string    logs;              // compile log (may be empty on success)
};

}  // namespace cdi::build
