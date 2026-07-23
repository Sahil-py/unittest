// cbt/change_set.h - Change-Based Testing inputs (M3, Stage 3 Wave 1).
//
// CBT is a PURE selection function: it decides WHAT should run, never builds, never executes. These types
// are Product-safe metadata (plain strings) - NO engine types, NO orchestrator types. A ChangeSet is what
// the selection reacts to; it is produced by the ChangeDetector (analyze_changes) or supplied by the user.
//
// DEPENDENCIES  std only.

#pragma once

#include <compare>
#include <string>
#include <utility>
#include <vector>

namespace cdi::cbt {

// A test's stable identity (mirrors the orchestrator identity as strings; engine-free).
struct TestKey {
    std::string source_unit;
    std::string function;
    std::string name;
    auto operator<=>(const TestKey&) const = default;   // total order (deterministic selection output)
};

// The detected changes driving selection. Metadata only - never compiler output or generated code.
struct ChangeSet {
    std::vector<std::string>                          changed_units;       // source units that changed
    std::vector<std::pair<std::string, std::string>> changed_functions;   // (unit, function) that changed
    std::vector<TestKey>                             changed_identities;   // explicit user selection
    bool code_changed = false;   // BuildSignature summary differs from the previous run
    bool data_changed = false;   // DataFingerprint summary differs from the previous run

    [[nodiscard]] bool empty() const noexcept {
        return changed_units.empty() && changed_functions.empty() && changed_identities.empty()
            && !code_changed && !data_changed;
    }
};

}  // namespace cdi::cbt
