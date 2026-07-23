// buildapi/src/test_suite.cpp - opaque TestSuite handle implementation (M1).

#include "buildapi/test_suite.h"
#include "buildapi/test_suite_builder.h"

#include "test_suite_internal.h"

#include <utility>

namespace cdi::api {

TestSuite::TestSuite() : impl_(std::make_unique<Impl>()) {}
TestSuite::~TestSuite() = default;
TestSuite::TestSuite(TestSuite&&) noexcept = default;
TestSuite& TestSuite::operator=(TestSuite&&) noexcept = default;

std::size_t TestSuite::size() const noexcept { return impl_ ? impl_->projects.size() : 0; }
bool        TestSuite::empty() const noexcept { return size() == 0; }

TestSuite::Impl*       TestSuite::impl() noexcept       { return impl_.get(); }
const TestSuite::Impl* TestSuite::impl() const noexcept { return impl_.get(); }

TestSuite make_test_suite(std::vector<cdi::testmodel::TestProject> projects) {
    TestSuite s;
    s.impl()->projects = std::move(projects);
    return s;
}

}  // namespace cdi::api
