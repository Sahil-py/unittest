// buildorchestrator/header_bundle_producer.h - produce the HeaderBundle (P3 Stage 2, S2.3).
//
// make_header_bundle emits {compat, runtime} from the engine FRONTEND CompilerProfile (+coverage flag),
// reusing the existing HarnessGenerator header methods - NO new renderer, Engine responsibilities
// unchanged (blocking-spec resolution). The two header methods are independent of the Semantic/Program
// models (verified in harness_generator.cpp), so default-constructed models suffice; the ONLY real input
// is the frontend profile + coverage flag. HeaderBundle is ENVIRONMENT-LEVEL and cached per
// (profile, coverage) by the caller - it is never duplicated into a RenderRequest.
//
// DEPENDENCIES  header_bundle.h + generation/harness_generator.h + coverage runtime + engine models.

#pragma once

#include "buildorchestrator/header_bundle.h"

#include "generation/harness_generator.h"     // cdi::generation::HarnessGenerator
#include "coverage/coverage_report.h"          // cdi::coverage::generate_coverage_runtime
#include "profile/compiler_profile.h"          // cdi::profile::CompilerProfile
#include "semantic/semantic_model.h"           // default-constructed (unused by the header methods)
#include "analysis/program_model.h"            // default-constructed (unused by the header methods)

namespace cdi::build {

// Produce the compiler-specific harness headers. Deterministic per (frontend profile, coverage flag).
[[nodiscard]] inline HeaderBundle
make_header_bundle(const cdi::profile::CompilerProfile& profile, bool coverage) {
    cdi::semantic::SemanticModel sema;    // the header methods do not read these (compat = profile-driven,
    cdi::analysis::ProgramModel  prog;    // runtime = a constant block); required only by the constructor.
    cdi::generation::HarnessGenerator hg(sema, prog, &profile);

    HeaderBundle hb;
    hb.compat  = hg.generate_compat_header();
    hb.runtime = hg.generate_runtime_header();
    if (coverage) hb.runtime += cdi::coverage::generate_coverage_runtime();
    return hb;
}

}  // namespace cdi::build
