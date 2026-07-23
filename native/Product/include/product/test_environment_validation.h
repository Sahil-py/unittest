// product/test_environment_validation.h - TestEnvironment validation (P0 Stage 5).
//
// WHAT THIS IS
//   Pure analysis of a TestEnvironment into diagnostics. It ANALYZES the model; it does not manage
//   it. Specifically it:
//     - does not modify the model (takes it by const reference)
//     - touches no files, no JSON, no persistence, no lifecycle
//     - reuses Core's Diagnostic infrastructure (no Product-specific diagnostic type is invented)
//
// SEVERITY MODEL (P0 Validation Spec)  Error blocks; Warning/Info do not. Category::Configuration.
//
// SCOPE  The structural, FILESYSTEM-FREE subset of the P0 Validation Spec:
//     missing name / id            -> Error   (V9)
//     empty unit path              -> Error   (V3)
//     duplicate unit path          -> Error   (V1)
//     empty environment (no units) -> Warning (V6)
//     malformed define             -> Warning (V4)
//     non-UUT reserved role        -> Info    (V11)
//   Filesystem-dependent rules (e.g. path existence, V2) are intentionally excluded - validation
//   must not touch files. Persistence-framing rules (object_kind / schema_version / unknown fields,
//   V7/V8/V10) belong to the deserializer (Stage 3), not to model validation. "Missing compiler"
//   (V5) is N/A in P0.
//
// DEPENDENCIES  Core (diagnostic) + the domain model. Product depends on Core only.

#pragma once

#include "product/test_environment.h"
#include "product/dependency_facts.h"

#include "core/diagnostic.h"

namespace cdi::product {

// Tier-1 (structural, engine-independent) validation. Raises every finding into `sink`. Accumulator
// style: the sink is not cleared, so a caller may aggregate these with other diagnostics.
// Deterministic: an identical model yields an identical diagnostic set (sink.sorted() /
// sink.content_hash()). This overload is UNCHANGED across P1.
void validate(const TestEnvironment& env, core::DiagnosticSink& sink);

// Tier-2 (fact-aware) validation. Runs Tier-1 first (reused, unchanged), then the analysis-aware rules
// (0020-0022) using `facts`. CONSUMES `facts` by const reference: it never owns or modifies the facts,
// never modifies the environment, and produces diagnostics only (no proposals, no repairs). When
// `facts` is empty, it behaves exactly like Tier-1 (there is nothing analysis-aware to check).
void validate(const TestEnvironment& env, const DependencyFacts& facts, core::DiagnosticSink& sink);

}  // namespace cdi::product
