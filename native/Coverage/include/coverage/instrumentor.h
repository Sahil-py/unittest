// coverage/instrumentor.h - source-to-source coverage instrumentation (M13).
//
// Rewrites the CUT source (the exact bytes the AST spans index into) to insert plain-C probes:
//   - a statement probe before each block-item statement,
//   - a decision wrap around each if/while/for/do condition (records TRUE and FALSE outcomes),
//   - condition wraps around the atomic operands of a compound decision (&&/||),
//   - a case probe at each switch case.
// The probes are plain C calls (cdi_cov_mark / cdi_dec / cdi_cond) so the instrumented source
// compiles with ANY compiler, including TASKING ctc.

#pragma once

#include "coverage/coverage_model.h"
#include "frontend/ast.h"
#include "frontend/source_manager.h"

#include <string>
#include <string_view>

namespace cdi::coverage {

class Instrumentor {
public:
    // Instrument the body of a function. `cut_source` must be the bytes the AST spans reference.
    // Returns the instrumented source; fills `plan` with the placed points.
    [[nodiscard]] std::string instrument(std::string_view cut_source,
                                         const frontend::Stmt* body,
                                         const frontend::SourceManager& sm,
                                         core::FileId file,
                                         CoveragePlan& plan);
};

}  // namespace cdi::coverage
