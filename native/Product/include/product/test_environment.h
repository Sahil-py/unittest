// product/test_environment.h - the in-memory TestEnvironment domain model (P0 Stage 2).
//
// WHAT THIS IS
//   The declarative user intent for one test environment: its identity, where code is found
//   (SearchList), and which source files are Units Under Test. This is the Product layer's core
//   object (Canonical Architecture / Product Object Model), holding USER INTENT ONLY.
//
// WHAT THIS IS NOT (deliberately, per P0 staging)
//   - NOT persistence: the model knows nothing about JSON, files, schema_version, or migration.
//     `object_kind`/`schema_version` are persistence framing, not domain data, so they are absent
//     here. (Stage 3.)
//   - NOT lifecycle: no id minting, no create/save, no dirty state. The model HOLDS an `id`;
//     assigning one is a lifecycle concern. (Stage 4.)
//   - NOT validation, NOT derived state, NOT analysis facts. (Later stages / never.)
//
// CONVENTION
//   Modelled as public-field value structs with defaulted value semantics - matching the codebase's
//   data-model style (e.g. cdi::testmodel::ParamSig / CutInfo). The design specifies no invariants
//   that require encapsulation, so getters/setters would be premature convenience APIs.
//
// DEPENDENCIES  Standard library only. (Product depends on Core; this header needs nothing beyond std.)

#pragma once

#include "product/stub_decision.h"
#include "product/compiler_config.h"
#include "product/coverage_config.h"

#include <string>
#include <vector>

namespace cdi::product {

// One source file designated for the environment.
//
// `role` is a RESERVED field (P0 Design Spec 2.1). P0 only ever uses "UUT". It is a std::string,
// not an enum, so that a future role value (StubbedDependent/DontStub are P1 concepts) can be
// carried and preserved without this model interpreting it or committing to the P1 role set now.
struct Unit {
    std::string path;            // the source file designated a Unit Under Test
    std::string role = "UUT";    // reserved; P0 fixes this to "UUT"

    // Value equality (order/content of fields). Synthesizes operator!= in C++20.
    bool operator==(const Unit&) const = default;
};

// Where code is found. Ordered lists - order is user intent and is never normalized away.
struct SearchList {
    std::vector<std::string> source_dirs;    // directories of source files
    std::vector<std::string> include_dirs;   // include search paths
    std::vector<std::string> defines;        // preprocessor defines: "NAME" or "NAME=VALUE"

    bool operator==(const SearchList&) const = default;
};

// The declarative definition of one test environment. A value type of pure user intent.
struct TestEnvironment {
    std::string id;              // stable identity, independent of name/path. Assigned by a later
                                 // lifecycle stage (Stage 4); empty on a freshly-constructed model.
    std::string name;            // human-facing identity
    std::string description;     // optional free text
    SearchList  search_list;     // where code is found
    std::vector<Unit> units;     // the Units Under Test (order preserved)

    // Function-level stub overrides (SBF), P1 Stage 2. Persisted user intent; default empty. Order
    // preserved. A unit-level default lives in Unit.role; these override individual functions.
    std::vector<StubDecision> stub_decisions;

    // Per-environment build configuration (P2 Stage A). Persisted portable intent; default empty
    // (no compiler configured). Holds NO toolchain path - resolution is machine-local (P3).
    CompilerConfiguration compiler;

    // Per-environment coverage configuration (P2 Stage B). Persisted portable intent; default kind
    // "None". Holds NO coverage data or reports - instrumentation/collection is P3.
    CoverageConfiguration coverage;

    // Definition equality: memberwise, order-sensitive over search_list, units and stub_decisions.
    // This is the "semantic model equality of the definition" later stages compare for round-trip,
    // and it is what makes the session's snapshot dirty tracking cover stub decisions with no new code.
    bool operator==(const TestEnvironment&) const = default;
};

}  // namespace cdi::product
