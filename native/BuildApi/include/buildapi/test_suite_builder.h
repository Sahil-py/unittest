// buildapi/test_suite_builder.h - ENGINE-FACING TestSuite construction (M1, Stage 3 Wave 1).
//
// This header names the engine TestProject type, so it is NOT Product-safe: only engine-side glue (the
// application's generation layer, or tests) includes it to fill a TestSuite. Product includes test_suite.h
// (opaque) and never this. This is the ONE place engine test models enter the api layer.
//
// DEPENDENCIES  test_suite.h + testmodel/test_case.h (engine).

#pragma once

#include "buildapi/test_suite.h"

#include "testmodel/test_case.h"

#include <vector>

namespace cdi::api {

// Wrap engine TestProjects into an opaque TestSuite handle for a BuildSession to consume.
[[nodiscard]] TestSuite make_test_suite(std::vector<cdi::testmodel::TestProject> projects);

}  // namespace cdi::api
