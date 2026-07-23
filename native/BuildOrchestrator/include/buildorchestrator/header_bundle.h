// buildorchestrator/header_bundle.h - compiler-specific harness headers (P3 Stage 2, S2.0).
//
// Carries {compat, runtime} produced ONCE per engine frontend CompilerProfile (+coverage), consumed by
// render_suite. This is the PRODUCED ARTIFACT - it holds no profile pointer; the producer is
// make_header_bundle() (S2.3). Distinct from the build "toolchain profile" (ADR-028).
//
// DEPENDENCIES  std only (leaf).

#pragma once

#include <string>

namespace cdi::build {

// Immutable value after production. Cached per (frontend profile, coverage flag).
struct HeaderBundle {
    std::string compat;    // TASKING-neutralising header (profile-driven)
    std::string runtime;   // stub observation/config/reporting runtime (+ coverage runtime if enabled)

    bool operator==(const HeaderBundle&) const = default;
};

}  // namespace cdi::build
