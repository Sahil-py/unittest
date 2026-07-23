// buildorchestrator/selection.h - which test cases to run (P3 Stage 2, S2.0).
//
// An injectable set of TestIdentity - the seam a future Change-Based Testing / Groups / Suites plugs into
// (a group/suite is a named Selection; CBT produces a subset()). Contracts only: no dispatch here.
//
// DEPENDENCIES  test_identity.h + std. No engine/product headers.

#pragma once

#include "buildorchestrator/test_identity.h"

#include <string>
#include <utility>
#include <vector>

namespace cdi::build {

// Immutable value describing the execution target set. Built by the caller/facade; consumed by S2.5.
struct Selection {
    enum class Kind { All, One, Subset };

    Kind                      kind = Kind::All;
    std::vector<TestIdentity> ids;   // empty when All; size==1 when One; non-empty when Subset

    bool operator==(const Selection&) const = default;

    [[nodiscard]] static Selection all() { return Selection{Kind::All, {}}; }
    [[nodiscard]] static Selection one(TestIdentity id) {
        return Selection{Kind::One, std::vector<TestIdentity>{std::move(id)}};
    }
    [[nodiscard]] static Selection subset(std::vector<TestIdentity> ids) {
        return Selection{Kind::Subset, std::move(ids)};
    }

    [[nodiscard]] bool matches_all() const noexcept { return kind == Kind::All; }
};

[[nodiscard]] inline std::string to_string(const Selection& s) {
    switch (s.kind) {
        case Selection::Kind::All:    return "all";
        case Selection::Kind::One:    return s.ids.empty() ? "one(?)" : "one(" + to_string(s.ids.front()) + ")";
        case Selection::Kind::Subset: return "subset(" + std::to_string(s.ids.size()) + ")";
    }
    return "all";
}

}  // namespace cdi::build
