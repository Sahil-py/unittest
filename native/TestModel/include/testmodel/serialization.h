// testmodel/serialization.h - persist/load the canonical TestProject, with schema migration.
//
// PURPOSE
//   Serialise a TestProject to JSON and back. A persisted document carries schema_version;
//   loading MIGRATES an older document forward to kCurrentSchemaVersion before building the
//   model, so future field additions (coverage, oracle expected-values, execution history)
//   never break existing saved projects.
//
// DEPENDENCIES  testmodel/test_case, testmodel/json.

#pragma once

#include "testmodel/test_case.h"

#include <string>

namespace cdi::testmodel {

// Serialise to a JSON document string.
[[nodiscard]] std::string serialize(const TestProject& project);

// Parse a JSON document, migrate it to the current schema, and build the project.
// On parse failure returns false and fills `error`.
[[nodiscard]] bool deserialize(std::string_view text, TestProject& out, std::string& error);

}  // namespace cdi::testmodel
