// buildorchestrator/render_assembly.h - RenderRequest assembly (P3 Stage 2, S2.1).
//
// Turns an Environment + its TestProjects into per-UUT RenderRequests: applies role->CUT selection (only
// role==UUT units are rendered) and the default auto-stub model, SURFACING (never silently dropping) any
// stub_decisions override that generation cannot honor (the known Engine gap, ADR-028). Pure and
// deterministic: no rendering, no compiler, no filesystem, no cache. HeaderBundle is NOT here - it is
// env-level and is paired with the requests downstream (S2.3).
//
// DEPENDENCIES  association.h + render_request.h + product roles/stub decisions + std.

#pragma once

#include "buildorchestrator/association.h"
#include "buildorchestrator/render_request.h"

#include "product/stub_decision.h"    // cdi::product::kStateReal / kStateStubbed
#include "product/unit_role.h"        // cdi::product::kRoleUUT

#include <span>
#include <string>
#include <unordered_set>
#include <vector>

namespace cdi::build {

namespace detail {
// Classify one unit's stub_decisions against the project's DEFAULT auto-stub set (stub_sigs) and its
// compiled-in CUTs, emitting a StubOverrideNotice ONLY for overrides generation cannot apply.
[[nodiscard]] inline std::vector<StubOverrideNotice>
stub_notices_for(const product::TestEnvironment& env, const product::Unit& unit,
                 const cdi::testmodel::TestProject& project) {
    std::unordered_set<std::string> stubbed;   // functions the default already stubs (analysis externals)
    for (const auto& s : project.stub_sigs) stubbed.insert(s.name);

    const std::string unit_key = norm_path(unit.path);
    std::vector<StubOverrideNotice> notices;
    for (const product::StubDecision& d : env.stub_decisions) {
        if (norm_path(d.unit_path) != unit_key) continue;
        const bool is_stubbed = stubbed.count(d.function) != 0;
        if (d.state == product::kStateStubbed) {
            // Requesting a stub is satisfied iff the default already stubs it; otherwise unsupported.
            if (!is_stubbed)
                notices.push_back(StubOverrideNotice{d.unit_path, d.function, "stubbed",
                    "generation stubs only analysis-derived externals; cannot force-stub this function"});
        } else if (d.state == product::kStateReal) {
            // Requesting real linkage is satisfied iff it is NOT auto-stubbed; otherwise unsupported.
            if (is_stubbed)
                notices.push_back(StubOverrideNotice{d.unit_path, d.function, "real",
                    "an auto-stubbed external cannot be linked real in a self-contained harness"});
        }
        // Unknown state values are a Product-validation concern, not surfaced here.
    }
    return notices;
}
}  // namespace detail

// Assemble one RenderRequest per UUT unit. Duplicate/ambiguous association propagates as a build error.
[[nodiscard]] inline core::Result<std::vector<RenderRequest>>
assemble_render_requests(const product::TestEnvironment& env,
                         std::span<const cdi::testmodel::TestProject> projects) {
    core::Result<AssociationResult> assoc = associate(env, projects);
    if (!assoc) return assoc.error();

    std::vector<RenderRequest> requests;
    for (const AssociatedProject& ap : assoc.value().associated) {
        if (ap.unit->role != product::kRoleUUT) continue;   // only UUT units are rendered as CUTs
        RenderRequest rr;
        rr.project          = ap.project;
        rr.coverage_enabled = ap.project->coverage_enabled;  // invariant: == project->coverage_enabled
        rr.unsupported      = detail::stub_notices_for(env, *ap.unit, *ap.project);
        requests.push_back(std::move(rr));
    }
    return requests;
}

}  // namespace cdi::build
