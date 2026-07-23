// buildorchestrator/build_signature.h - the CODE-axis cache key (P3 Stage 2, S2.0).
//
// Deterministic identity of a BUILDABLE environment: the code axis ONLY (units, roles, search_list,
// defines, compiler config, stub policy). It NEVER includes test-case data - that is DataFingerprint, a
// SEPARATE header (the two-axis wall is physical, not conventional). Keying the cache here is what lets a
// future data-driven harness drop the rebuild-on-data-edit with NO signature change (ADR-028).
//
// DEPENDENCIES  std + Core hashing only (leaf). MUST NOT include data_fingerprint.h or any test-data type.

#pragma once

#include "core/hash.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace cdi::build {

// Immutable value. Also embedded inside a cached BuildArtifact. Used as an unordered_map cache key.
struct BuildSignature {
    std::uint64_t code_hash = 0;      // hash of the canonical env definition (deterministic, timestamp-free)
    std::string   toolchain_id;       // resolved toolchain profile id ("gcc-host"/"host-msvc")
    std::string   toolchain_version;  // compiler --version / vcvars marker (may be empty)
    std::string   generator_version;  // engine generation/renderer version tag

    bool operator==(const BuildSignature&) const = default;

    struct Hash {
        [[nodiscard]] std::size_t operator()(const BuildSignature& s) const noexcept {
            core::Hasher h;
            h.write_u64(s.code_hash)
             .write_string(s.toolchain_id)
             .write_string(s.toolchain_version)
             .write_string(s.generator_version);
            return static_cast<std::size_t>(h.finish());
        }
    };
};

}  // namespace cdi::build
