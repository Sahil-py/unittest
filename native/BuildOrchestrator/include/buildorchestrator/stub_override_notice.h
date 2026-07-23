// buildorchestrator/stub_override_notice.h - a surfaced (never silent) unsupported override (S2.0).
//
// Records a Product stub_decisions / DontStub override that generation CANNOT apply (the known Engine gap
// per ADR-028: stubs are analysis-derived; TestProjectBuilder accepts no per-function stub policy). Stage 2
// SURFACES these rather than silently dropping them. When Rich SmartStubs lands, these stop being produced.
//
// DEPENDENCIES  std only (leaf).

#pragma once

#include <string>

namespace cdi::build {

// Immutable diagnostic value produced by S2.1, carried on RenderRequest, consumed by the facade/UI.
struct StubOverrideNotice {
    std::string unit_path;   // the owning unit (matches a Unit.path)
    std::string function;    // the function within that unit
    std::string requested;   // "real" | "stubbed" | "DontStub"
    std::string reason;      // why the override could not be applied

    bool operator==(const StubOverrideNotice&) const = default;
};

}  // namespace cdi::build
