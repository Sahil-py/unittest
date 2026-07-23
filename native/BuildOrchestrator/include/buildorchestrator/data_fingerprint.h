// buildorchestrator/data_fingerprint.h - the TEST-DATA axis (P3 Stage 2, S2.0).
//
// Detects RESULT staleness on a test-data edit - SEPARATE from the build. It is NEVER a build cache key.
// Kept in its own header (not including build_signature.h) so the two axes can never be conflated (frozen,
// ADR-028). Consumed later by CBT (which data changed) without a shape change.
//
// DEPENDENCIES  std + Core hashing only (leaf). MUST NOT include build_signature.h.

#pragma once

#include "core/hash.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace cdi::build {

// Immutable value. per_unit is kept sorted by source_unit with unique keys (producer guarantee, S2.2).
struct DataFingerprint {
    std::vector<std::pair<std::string, std::uint64_t>> per_unit;   // source_unit -> hash(its cases/oracle)

    bool operator==(const DataFingerprint&) const = default;

    // A quick "did any test data change" fold over the sorted entries (order-dependent by construction).
    [[nodiscard]] std::uint64_t combined() const noexcept {
        core::Hasher h;
        for (const auto& [unit, hash] : per_unit) h.write_string(unit).write_u64(hash);
        return h.finish();
    }
};

}  // namespace cdi::build
