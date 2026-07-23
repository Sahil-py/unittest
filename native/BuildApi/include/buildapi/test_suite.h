// buildapi/test_suite.h - an OPAQUE handle to an environment's tests (M1, Stage 3 Wave 1).
//
// Product receives a TestSuite and passes it to a BuildSession; it NEVER sees the engine TestProject type.
// The handle names only `TestSuite::Impl` (api-owned, forward-declared/incomplete) - the engine types live
// inside Impl, defined privately. A TestSuite is populated ENGINE-SIDE via test_suite_builder.h (which
// Product does not include).
//
// DEPENDENCIES  std only (Product-safe: no engine header).

#pragma once

#include <cstddef>
#include <memory>

namespace cdi::api {

class TestSuite {
public:
    TestSuite();
    ~TestSuite();
    TestSuite(TestSuite&&) noexcept;
    TestSuite& operator=(TestSuite&&) noexcept;
    TestSuite(const TestSuite&) = delete;
    TestSuite& operator=(const TestSuite&) = delete;

    [[nodiscard]] std::size_t size() const noexcept;   // number of test projects (UUTs)
    [[nodiscard]] bool empty() const noexcept;

    // Opaque, api-owned implementation. Product sees only this incomplete type - never an engine type.
    struct Impl;
    [[nodiscard]] Impl* impl() noexcept;
    [[nodiscard]] const Impl* impl() const noexcept;

private:
    std::unique_ptr<Impl> impl_;
};

}  // namespace cdi::api
