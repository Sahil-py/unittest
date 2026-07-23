// profile/standard_headers.h - the target's standard headers, DERIVED from its resolved ABI (M1).
//
// PURPOSE
//   A real compiler ships <stdint.h>, <stddef.h> and <stdbool.h>. A profile that models a
//   compiler but not that compiler's basic types is incomplete: without them `uint16_t` never
//   resolves, so every field typed with it is an unresolvable typedef. Nothing downstream can
//   then reason about it - the Strategy Engine correctly refuses to drive a type it cannot
//   resolve, and a function branching on such a field yields a single "nominal" test.
//
//   These headers are GENERATED from ResolvedAbiModel, never hand-written. The widths are the
//   target's own facts, the same ones M3 uses for layout. If the target has no type of a given
//   width, the corresponding typedef is OMITTED rather than approximated - code that needs it
//   then fails visibly instead of being silently mistyped.
//
// OWNERSHIP
//   This is target semantics needed for analysis, which belongs to CompilerProfile (M1) - not
//   to Compat. Compat answers "how do we run this on the host"; this answers "what does the
//   target's int actually mean", which analysis needs long before anything executes.
//
// DEPENDENCIES  profile/abi_model.h only. Nothing from Frontend/Analysis/Compat.

#pragma once

#include "profile/abi_model.h"

#include <string>
#include <vector>

namespace cdi::profile {

// One generated header: the name it must be #include'd by, and its full text.
struct StandardHeader {
    std::string name;   // e.g. "stdint.h"
    std::string text;
};

// The standard headers implied by `abi`. Deterministic: same ABI in, same bytes out.
[[nodiscard]] std::vector<StandardHeader> standard_headers(const ResolvedAbiModel& abi);

}  // namespace cdi::profile
