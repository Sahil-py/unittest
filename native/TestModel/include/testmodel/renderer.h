// testmodel/renderer.h - render the canonical TestProject to an executable C harness (M10).
//
// The C is a RENDERING of the TestCases; the model is the source of truth. Given the same
// project, rendering is deterministic. `compat` and `runtime` are the compiler-specific header
// pieces (from the profile-driven HarnessGenerator) - the only compiler-dependent inputs.

#pragma once

#include "testmodel/test_case.h"

#include <string>

namespace cdi::testmodel {

[[nodiscard]] std::string render_suite(const TestProject& project,
                                       const std::string& compat_header,
                                       const std::string& runtime_header);

// M6: the RUNTIME stub-configuration data a data-driven harness loads ("cdi_config.dat", written next to
// the executable). Pure DATA - no generated code. Rewriting it changes behaviour with NO rebuild, which is
// what makes stub configuration a data-axis concern. Empty/ignored unless TestProject.data_driven_config.
[[nodiscard]] std::string render_stub_data(const TestProject& project);

}  // namespace cdi::testmodel
