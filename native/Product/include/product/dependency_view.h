// product/dependency_view.h - the transient Dependency View (P1 Stage 4).
//
// WHAT THIS IS
//   A TRANSIENT PROJECTION over two inputs: a TestEnvironment (persisted user intent) and a
//   DependencyFacts value (derived data). It presents, per unit, the unit's functions with their
//   EFFECTIVE isolation (role + any explicit override) and the reason each unit is depended upon,
//   plus a "prototype-only" group of referenced symbols no unit defines ("stubbed subprograms").
//
// WHAT IT IS NOT
//   - It performs NO analysis and computes NO new dependency information. It only REARRANGES the two
//     inputs into a display shape (projection). Function lists, reasons and prototype-only symbols all
//     come from DependencyFacts; roles/overrides come from the environment.
//   - It NEVER modifies the environment (built from `const` inputs).
//   - It NEVER owns the DependencyFacts: it COPIES the data it needs into its own nodes, so the built
//     view is self-contained and does not outlive-depend on the facts object.
//   - It is DERIVED, TRANSIENT data: never persisted, never part of TestEnvironment, never part of
//     dirty tracking, never serialized. Rebuild it at any time with build_dependency_view().
//
// NOT THIS STAGE: no Analysis Adapter, no engine integration, no proposal generation, no automatic
//   stub decisions, no fact-aware validation.
//
// DEPENDENCIES  Product model + facts DTO (both Core/std only). No engine.

#pragma once

#include "product/test_environment.h"
#include "product/dependency_facts.h"

#include <string>
#include <string_view>
#include <vector>

namespace cdi::product {

// A function within a unit, as shown in the view.
struct FunctionNode {
    std::string name;
    std::string effective_state;   // "real" or "stubbed": projected from the unit role + any override
    bool        overridden = false;  // true iff an explicit StubDecision applies to this function

    bool operator==(const FunctionNode&) const = default;
};

// A unit and its functions, as shown in the view.
struct UnitNode {
    std::string path;
    std::string role;                     // the unit's role, taken from the environment
    std::vector<FunctionNode> functions;  // from DependencyFacts.functions[path], in facts order
    std::vector<ReasonEdge>   reasons;    // reason-for-dependency: facts edges whose to_unit == path

    [[nodiscard]] const FunctionNode* find_function(std::string_view name) const {
        for (const auto& f : functions) if (f.name == name) return &f;
        return nullptr;
    }

    bool operator==(const UnitNode&) const = default;
};

// The whole transient view. Value type; self-contained (holds no reference to env or facts).
struct DependencyView {
    std::vector<UnitNode>    units;            // one per environment unit, in environment order
    std::vector<std::string> prototype_only;   // referenced symbols no unit defines (sorted, dedup)

    [[nodiscard]] const UnitNode* find_unit(std::string_view path) const {
        for (const auto& u : units) if (u.path == path) return &u;
        return nullptr;
    }

    bool operator==(const DependencyView&) const = default;
};

// Build the transient view by projecting the environment (intent) through the facts (derived).
// Pure: does not modify the environment, does not own the facts, computes no analysis. Rebuildable
// at any time - calling it again with the same inputs yields an equal view.
[[nodiscard]] DependencyView build_dependency_view(const TestEnvironment& env, const DependencyFacts& facts);

}  // namespace cdi::product
