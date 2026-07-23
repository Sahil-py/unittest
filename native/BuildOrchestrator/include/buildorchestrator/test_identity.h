// buildorchestrator/test_identity.h - the stable test-case key (P3 Stage 2, S2.0).
//
// The SINGLE identity used everywhere in the Orchestrator: dispatch, outcomes, selection. NEVER the
// compiled-in harness index (which is derived and unstable). Frozen identity = (source_unit, cut, name).
// A std/core-only leaf: contracts core stays engine-free and cheap to compile.
//
// DEPENDENCIES  std + Core hashing only. No engine/product headers (leaf).

#pragma once

#include "core/hash.h"      // cdi::core::Hasher (deterministic FNV-1a)

#include <compare>
#include <cstddef>
#include <string>

namespace cdi::build {

// A stable, name-based test-case identity. Immutable value; created by S2.1 from TestProject/TestCase.
struct TestIdentity {
    std::string source_unit;   // the .c TU (== TestProject.source_unit)
    std::string cut;           // function-under-test (== TestCase.cut)
    std::string name;          // test-case name (== TestCase.name)

    // Ordering enables use as a std::map key; C++20 also synthesises == from a defaulted <=>.
    auto operator<=>(const TestIdentity&) const = default;

    // For unordered_map/unordered_set. Deterministic (Core Hasher), not std::hash.
    struct Hash {
        [[nodiscard]] std::size_t operator()(const TestIdentity& id) const noexcept {
            core::Hasher h;
            h.write_string(id.source_unit).write_string(id.cut).write_string(id.name);
            return static_cast<std::size_t>(h.finish());
        }
    };
};

[[nodiscard]] inline std::string to_string(const TestIdentity& id) {
    return id.source_unit + "::" + id.cut + "::" + id.name;
}

}  // namespace cdi::build
