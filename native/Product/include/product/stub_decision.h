// product/stub_decision.h - function-level stub decisions (P1 Stage 2).
//
// WHAT THIS IS
//   A StubDecision is a per-function isolation OVERRIDE (Stub-By-Function): for one function within one
//   unit, whether it is "real" or "stubbed". This is PERSISTED USER INTENT only - no analysis, no
//   dependency graph, no proposals, no engine identifiers, no derived data.
//
// IDENTITY (fixed by the P1 Technical Design; do not redesign)
//   (unit_path, function) - a stable, NAME-BASED key. It survives re-analysis because it is not tied
//   to any derived index or engine id; if the named function later disappears, the decision is retained
//   (intent is not silently dropped) and a LATER stage flags it. Stage 2 does no such fact-aware check.
//
// WHY strings for `state`
//   Same forward-compat rationale as UnitRole: an unknown future value round-trips and is flagged by
//   validation rather than dropped.
//
// DEPENDENCIES  Standard library only. (Product depends on Core; this header needs nothing beyond std.)

#pragma once

#include <string>
#include <string_view>

namespace cdi::product {

inline constexpr std::string_view kStateReal    = "real";
inline constexpr std::string_view kStateStubbed = "stubbed";

// True iff `state` is one of the defined StubState values.
[[nodiscard]] inline bool is_valid_state(std::string_view state) noexcept {
    return state == kStateReal || state == kStateStubbed;
}

// One function-level override. Identity is (unit_path, function).
struct StubDecision {
    std::string unit_path;   // the owning unit (matches a Unit.path)
    std::string function;    // the function within that unit
    std::string state;       // "real" or "stubbed"

    bool operator==(const StubDecision&) const = default;
};

}  // namespace cdi::product
