// buildapi/src/test_suite_internal.h - PRIVATE definition of TestSuite::Impl (M1).
//
// Holds the engine TestProjects behind the opaque handle. Included ONLY by the api .cpp files
// (test_suite.cpp, build_session.cpp) - never by a Product-facing header.

#pragma once

#include "buildapi/test_suite.h"

#include "testmodel/test_case.h"

#include <vector>

namespace cdi::api {

struct TestSuite::Impl {
    std::vector<cdi::testmodel::TestProject> projects;
};

}  // namespace cdi::api
