// buildorchestrator/dispatch_map.h - identity <-> harness index (P3 Stage 2, S2.0).
//
// Maps a stable TestIdentity to the harness's argv[1] index (render/cases order). Derived at build time,
// NEVER persisted, rebuilt each build (so it stays correct as tests are added/removed). The raw index is
// hidden here so addressing above the Orchestrator stays identity-based (ADR-028).
//
// DEPENDENCIES  test_identity.h + std (leaf).

#pragma once

#include "buildorchestrator/test_identity.h"

#include <cstddef>
#include <optional>
#include <vector>

namespace cdi::build {

// Immutable after construction. ordered[i] is the identity of harness index i (index == cases order).
struct DispatchMap {
    std::vector<TestIdentity> ordered;   // unique identities; matches the emitted harness exactly

    [[nodiscard]] std::optional<int> index_of(const TestIdentity& id) const {
        for (std::size_t i = 0; i < ordered.size(); ++i)
            if (ordered[i] == id) return static_cast<int>(i);
        return std::nullopt;
    }
    [[nodiscard]] std::size_t size() const noexcept { return ordered.size(); }
    [[nodiscard]] const TestIdentity& at(int index) const { return ordered.at(static_cast<std::size_t>(index)); }
};

}  // namespace cdi::build
