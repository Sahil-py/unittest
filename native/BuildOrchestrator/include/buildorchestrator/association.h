// buildorchestrator/association.h - Environment <-> TestProject identity join (P3 Stage 2, S2.1).
//
// The Build Orchestrator OWNS the association (D2 / ADR-028): the Environment logically owns its tests, and
// this join realizes it BY IDENTITY (Unit.path <-> TestProject.source_unit) - NOT by a Product->Engine
// reference. Pure and deterministic: no filesystem, no compiler, no cache. Ambiguity (a duplicated unit
// path or a duplicated project source_unit) is a build ERROR; an unmatched unit or an orphan project is a
// DIAGNOSTIC, not an error.
//
// This header reaches into Product (definition) and Engine (TestProject) - allowed because the Orchestrator
// is the composition root. Product/Engine include NONE of this (one-way edge).
//
// DEPENDENCIES  product/test_environment.h + testmodel/test_case.h + core/expected.h + std.

#pragma once

#include "product/test_environment.h"      // cdi::product::TestEnvironment / Unit
#include "testmodel/test_case.h"           // cdi::testmodel::TestProject

#include "core/expected.h"                  // core::Result / core::Status

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cdi::build {

// One matched (unit, its test suite). Non-owning views; the caller owns both.
struct AssociatedProject {
    const product::Unit*          unit = nullptr;
    const cdi::testmodel::TestProject* project = nullptr;
};

// The result of the join: matches in environment order + human diagnostics for the unmatched.
struct AssociationResult {
    std::vector<AssociatedProject> associated;   // one per matched unit (environment order)
    std::vector<std::string>       diagnostics;  // unmatched units, orphan projects
};

namespace detail {
// Path identity used by the join. Slash-normalised so "a\\b.c" and "a/b.c" are the same unit. (Case is
// preserved: two files differing only in case are treated as distinct identities, deliberately.)
[[nodiscard]] inline std::string norm_path(std::string_view p) {
    std::string s(p);
    for (char& c : s) if (c == '\\') c = '/';
    return s;
}
}  // namespace detail

// Join Environment units to TestProjects by identity. A duplicated unit path OR a duplicated project
// source_unit makes the association ambiguous -> InvalidState (build error).
[[nodiscard]] inline core::Result<AssociationResult>
associate(const product::TestEnvironment& env,
          std::span<const cdi::testmodel::TestProject> projects) {
    // Ambiguity is a build error, never a silent pick.
    for (std::size_t i = 0; i < env.units.size(); ++i)
        for (std::size_t j = i + 1; j < env.units.size(); ++j)
            if (detail::norm_path(env.units[i].path) == detail::norm_path(env.units[j].path))
                return core::Status::InvalidState;
    for (std::size_t i = 0; i < projects.size(); ++i)
        for (std::size_t j = i + 1; j < projects.size(); ++j)
            if (detail::norm_path(projects[i].source_unit) == detail::norm_path(projects[j].source_unit))
                return core::Status::InvalidState;

    AssociationResult r;
    std::vector<bool> matched(projects.size(), false);
    for (const product::Unit& u : env.units) {
        const std::string up = detail::norm_path(u.path);
        const cdi::testmodel::TestProject* found = nullptr;
        for (std::size_t k = 0; k < projects.size(); ++k) {
            if (detail::norm_path(projects[k].source_unit) == up) { found = &projects[k]; matched[k] = true; break; }
        }
        if (found) r.associated.push_back(AssociatedProject{&u, found});
        else       r.diagnostics.push_back("unit has no test project: " + u.path);
    }
    for (std::size_t k = 0; k < projects.size(); ++k)
        if (!matched[k])
            r.diagnostics.push_back("orphan test project (source_unit not in environment): " + projects[k].source_unit);
    return r;
}

}  // namespace cdi::build
