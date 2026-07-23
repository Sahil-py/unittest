// product/test_environment_store.h - persistence for TestEnvironment (P0 Stage 3).
//
// WHAT THIS IS
//   Serialize/deserialize between the TestEnvironment domain model and a JSON *document string*.
//   String level ONLY - no files, no paths, no atomic writes (that is lifecycle, Stage 4). All
//   JSON/schema knowledge lives here so the domain model stays persistence-agnostic.
//
// SHAPE
//   Free functions, mirroring the engine's own persistence surface (cdi::testmodel::serialize /
//   deserialize in testmodel/serialization.h). Errors reuse Core (core::Result / core::Status) -
//   no Product-specific error type is introduced.
//
// DEPENDENCIES  Core (json, expected/status) + the domain model. Product depends on Core only.

#pragma once

#include "product/test_environment.h"

#include "core/expected.h"   // core::Result / core::Status
#include "core/json.h"       // core::json::Value - the opaque carrier for preserved unknown keys

#include <string>
#include <string_view>

namespace cdi::product {

// Serialize a model to a canonical JSON document with a deterministic, fixed key order. Total: a
// valid in-memory model always serializes, so this cannot fail.
[[nodiscard]] std::string serialize(const TestEnvironment& env);

// Parse a JSON document into a model. Fails with a core::Status when the document is:
//   - not well-formed JSON                          -> MalformedInput
//   - missing/wrong object_kind                     -> MalformedInput
//   - missing/non-numeric schema_version            -> MalformedInput
//   - a newer schema_version than supported         -> Unsupported (refused, never mis-read)
//   - missing a required field (id, name)           -> MalformedInput  (no silent default)
//   - a unit without a required path                -> MalformedInput
// Unknown keys are ignored. Guarantees deserialize(serialize(x)) == x for every valid model.
[[nodiscard]] core::Result<TestEnvironment> deserialize(std::string_view text);

// --- Preserve-unknown variants (P1 Stage 0). The P0 signatures above are UNCHANGED. -------------
//
// `extras` is a JSON OBJECT holding the top-level keys the environment schema does not know.
// `deserialize(text, out_extras)` CAPTURES them; `serialize(env, extras)` RE-EMITS them, sorted, after
// the known keys - so unknown fields survive a load->save round-trip (forward compatibility). Extras
// belong to the persistence/lifecycle layer; they are NEVER part of TestEnvironment, which stays
// persistence-agnostic. With an empty/Null `extras`, serialize is byte-identical to the P0 form.
[[nodiscard]] std::string serialize(const TestEnvironment& env, const core::json::Value& extras);
[[nodiscard]] core::Result<TestEnvironment> deserialize(std::string_view text, core::json::Value& out_extras);

}  // namespace cdi::product
