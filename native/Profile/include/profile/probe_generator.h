// profile/probe_generator.h - abstract TypeDesc -> compilable C probe.
//
// PURPOSE
//   The reusable, compiler-agnostic half of validation: turn a TypeDesc into a standard-C
//   source file whose DWARF a backend can read. It emits PLAIN C; it does not know or care
//   which compiler will consume it.
//
// RESPONSIBILITY  Emit a self-contained .c probe + the symbol to inspect.
// DEPENDENCIES  Core, profile/type_desc, profile/compiler_invocation.
// THREAD SAFETY  Stateless. Shareable.
// COMPLEXITY  O(nodes) in the type tree.
//
// WHY IT LIVES HERE (not in the M2C tooling)
//   The GENERATION is pure and deterministic and belongs with the type descriptions. The
//   COMPILE-AND-READ-DWARF half is environment-specific and lives in the tooling backend.
//   Splitting them this way means the probe text can be unit-tested with no compiler at all.

#pragma once

#include "profile/compiler_invocation.h"
#include "profile/type_desc.h"

namespace cdi::profile {

class CProbeGenerator final : public IProbeGenerator {
public:
    [[nodiscard]] core::Result<Probe> generate(const TypeDesc& type) override;
};

}  // namespace cdi::profile
