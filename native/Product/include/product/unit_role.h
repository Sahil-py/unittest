// product/unit_role.h - the UnitRole value domain (P1 Stage 1).
//
// WHAT THIS IS
//   A unit's role has been the persisted `Unit.role` string since P0 (default "UUT"). From P1 on it
//   has a DEFINED set of valid values. This header is that vocabulary: string constants + a predicate
//   and the documented default. USER INTENT ONLY - no stub decisions, no analysis, no derived data.
//
// WHY strings, not an enum
//   Matches P0's forward-compat choice for this field: an unknown future value round-trips through the
//   model and is flagged by validation, rather than being dropped or forcing a premature closed enum.
//
// SEMANTICS
//   UUT              - the unit is compiled real and is under test
//   StubbedDependent - the unit is present but its functions are stubbed by default
//   DontStub         - the unit is linked real but is neither tested nor stubbed
//
// DEPENDENCIES  Standard library only. (Product depends on Core; this header needs nothing beyond std.)

#pragma once

#include <string_view>

namespace cdi::product {

inline constexpr std::string_view kRoleUUT              = "UUT";
inline constexpr std::string_view kRoleStubbedDependent = "StubbedDependent";
inline constexpr std::string_view kRoleDontStub         = "DontStub";

// The role assigned when a unit (or a legacy environment) does not specify one. Matches the P0 default.
inline constexpr std::string_view kDefaultRole = kRoleUUT;

// True iff `role` is one of the defined UnitRole values.
[[nodiscard]] inline bool is_valid_role(std::string_view role) noexcept {
    return role == kRoleUUT || role == kRoleStubbedDependent || role == kRoleDontStub;
}

}  // namespace cdi::product
