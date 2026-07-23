// coverage/coverage_report.h - coverage runtime (plain C) + result parsing + summary (M13).

#pragma once

#include "coverage/coverage_model.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace cdi::coverage {

// The plain-C coverage runtime injected into the harness. Bit array + probe functions; no
// compiler extensions, so it survives TASKING ctc.
[[nodiscard]] std::string generate_coverage_runtime();

struct CoverageResult {
    std::unordered_map<std::string, std::vector<std::uint32_t>> per_test;  // test -> fired ids
    std::vector<std::uint32_t> aggregate;                                  // union of all fired
};

// Parse "CDI_COV <test> <id>" lines from harness stdout.
[[nodiscard]] CoverageResult parse_coverage(const std::string& stdout_text);

// Summarise a plan against a set of fired ids (statement/branch/decision/condition).
[[nodiscard]] CoverageSummary summarize(const CoveragePlan& plan, const std::vector<std::uint32_t>& fired);

}  // namespace cdi::coverage
