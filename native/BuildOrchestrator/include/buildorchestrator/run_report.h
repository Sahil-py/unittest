// buildorchestrator/run_report.h - one build+run aggregate (P3 Stage 2, S2.0).
//
// The facade's return: build status + per-test outcomes + a coverage hook. A build failure short-circuits
// execution (build_status set => outcomes empty - the frozen rule). CoverageSummary is a present-but-empty
// placeholder so additional coverage attaches later without a shape break.
//
// DEPENDENCIES  build_signature.h + build_failure.h + test_outcome.h + std.

#pragma once

#include "buildorchestrator/build_failure.h"
#include "buildorchestrator/build_signature.h"
#include "buildorchestrator/test_outcome.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace cdi::build {

// Reserved placeholder for Stage 2 (coverage lands later). Present-but-empty by design.
struct CoverageSummary {
    bool operator==(const CoverageSummary&) const = default;
    [[nodiscard]] bool empty() const noexcept { return true; }
};

struct RunReport {
    BuildSignature                 signature;      // what was built
    std::optional<BuildFailure>    build_status;   // empty => build OK
    std::vector<TestOutcome>       outcomes;       // one per executed identity (empty if build failed)
    std::optional<CoverageSummary> coverage;       // empty in Stage 2 (the hook)
    std::vector<std::string>       trace;          // BuildTrace lines (if enabled)

    [[nodiscard]] bool built() const noexcept { return !build_status.has_value(); }

    [[nodiscard]] std::size_t passed() const noexcept {
        std::size_t n = 0;
        for (const auto& o : outcomes) if (o.passed) ++n;
        return n;
    }
};

}  // namespace cdi::build
