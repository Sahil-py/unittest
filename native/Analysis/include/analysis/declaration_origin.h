// analysis/declaration_origin.h - where a declaration came from (M6.5 Declaration Attribution).
//
// PURPOSE
//   A compiler-preprocessed translation unit (.i) inlines the user's source, the project headers,
//   AND the compiler's runtime/intrinsic/system headers. Only the user's program should enter the
//   program model. DeclarationOrigin records, per declaration, which of those it came from - so
//   Analysis can keep the user's program and drop the toolchain's.
//
// COMPUTED ONCE
//   The origin is derived exactly once (in Analysis) from the declaration's byte offset via the
//   M4 SourceMapper. Every downstream module consumes the stored origin; none guesses. This
//   replaces the previous name-based `classify_origin` heuristic.
//
// DEPENDENCIES  none (forward-declares Symbol). A leaf value type.

#pragma once

#include <cstdint>
#include <string_view>

namespace cdi::semantic { struct Symbol; }

namespace cdi::analysis {

struct DeclarationOrigin {
    // The original declaring file (from the .i's linemarkers), for reporting/traceability.
    std::string_view file;

    // The minimum classification the pipeline needs: is this the user's program, or the toolchain's?
    //   UserProgram - user source + project headers (files under the project's own directories)
    //   Toolchain   - compiler/system headers (files under the compiler's include tree)
    //   Unknown     - no linemarker governs it (e.g. the rendered path, which has none) -> treated
    //                 as UserProgram, so behaviour is unchanged where attribution does not apply.
    enum class Kind : std::uint8_t { Unknown, UserProgram, Toolchain } kind = Kind::Unknown;

    [[nodiscard]] bool is_toolchain() const noexcept { return kind == Kind::Toolchain; }
};

// Attributes a symbol's declaration to its origin. Implemented by the Engine, which owns the
// SourceMapper (built from the .i's linemarkers) and knows the project's own directories. Analysis
// calls it and performs no origin guessing of its own.
class IOriginAttributor {
public:
    virtual ~IOriginAttributor() = default;
    [[nodiscard]] virtual DeclarationOrigin attribute(const cdi::semantic::Symbol* sym) const = 0;
};

}  // namespace cdi::analysis
