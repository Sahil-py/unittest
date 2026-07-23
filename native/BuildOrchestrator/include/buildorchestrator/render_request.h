// buildorchestrator/render_request.h - one harness to render (P3 Stage 2, S2.0).
//
// The per-TestProject unit of rendering, produced by S2.1 after association + role/stub mapping. NON-OWNING
// over the TestProject (owned by the caller). HeaderBundle is deliberately NOT here: it is env-level, not
// per-request (Interface Review I-2). coverage_enabled is the authoritative env intent and MUST equal
// project->coverage_enabled (invariant enforced by S2.1, not the DTO).
//
// This header reaches into the Engine (TestProject) - allowed because the Build Orchestrator is the
// composition root; Product must NOT include this header (one-way edge).
//
// DEPENDENCIES  testmodel/test_case.h (TestProject) + stub_override_notice.h.

#pragma once

#include "buildorchestrator/stub_override_notice.h"

#include "testmodel/test_case.h"   // cdi::testmodel::TestProject

#include <string_view>
#include <vector>

namespace cdi::build {

// Immutable view. Copyable (shallow - pointer copy) + movable.
struct RenderRequest {
    const cdi::testmodel::TestProject* project = nullptr;   // the suite to render (non-owning, non-null)
    bool                               coverage_enabled = false;   // == project->coverage_enabled
    std::vector<StubOverrideNotice>    unsupported;                // overrides that couldn't be applied

    bool operator==(const RenderRequest&) const = default;

    // Precondition: project != nullptr.
    [[nodiscard]] std::string_view source_unit() const { return project->source_unit; }
};

}  // namespace cdi::build
