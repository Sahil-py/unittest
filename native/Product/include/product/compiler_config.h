// product/compiler_config.h - per-environment compiler configuration (P2 Stage A).
//
// WHAT THIS IS
//   The PORTABLE, PERSISTED specification of how an environment is built: which compiler profile/family
//   (by NAME), the per-environment compiler flags, and the target type model. USER INTENT ONLY - no
//   analysis, no derived data.
//
// WHAT IT DELIBERATELY DOES NOT HOLD (rule: toolchain paths remain machine-local, P3)
//   No toolchain/executable path, no vcvars path, no discovered compiler. `profile` is a NAME that a
//   later build stage (P3) resolves machine-locally to a concrete toolchain; the path never enters the
//   environment. This keeps the environment portable under SCM.
//
// WHY strings for `profile` / dialect switches
//   Same forward-compat choice as UnitRole / StubState: an unknown future value round-trips and is
//   flagged by validation rather than dropped.
//
// DEPENDENCIES  Standard library only. (Product depends on Core; this header needs nothing beyond std.)

#pragma once

#include <string>
#include <vector>

namespace cdi::product {

// The target type model - portable, semantic build settings (the CCAST_.CFG word-size/dialect analogue).
// A default-constructed TargetModel is "unset" (all sizes 0, no dialect switches).
struct TargetModel {
    int int_bits        = 0;   // sizeof(int)       in bits (0 = unset)
    int long_bits       = 0;   // sizeof(long)      in bits (0 = unset)
    int long_long_bits  = 0;   // sizeof(long long) in bits (0 = unset)
    int pointer_bits    = 0;   // sizeof(void*)     in bits (0 = unset)
    std::vector<std::string> dialect;   // dialect switches, e.g. "has_long_long" (ordered)

    bool operator==(const TargetModel&) const = default;
};

// Per-environment build specification. Portable: no toolchain path (machine-local resolution is P3).
struct CompilerConfiguration {
    std::string profile;               // portable compiler profile/family NAME (never a path)
    std::vector<std::string> flags;    // per-environment compiler flags (ordered)
    TargetModel target;                // target type model

    bool operator==(const CompilerConfiguration&) const = default;

    // Trivial state inspection (NOT analysis): true when nothing has been configured yet.
    [[nodiscard]] bool empty() const noexcept {
        return profile.empty() && flags.empty() && target == TargetModel{};
    }
};

}  // namespace cdi::product
