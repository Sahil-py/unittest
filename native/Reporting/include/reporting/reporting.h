// reporting/reporting.h - Certification & Reporting (M16).
//
// PURPOSE
//   Requirements Import, Evidence Management, Traceability, and Certification Reporting - all as a
//   CONSUMER of the canonical TestModel. Every report is produced SOLELY from persisted data plus
//   deterministic derived calculations (coverage roll-ups from the persisted coverage plan + fired
//   ids; requirement status from last results; regression counts from execution history). Reporting
//   never re-runs the engine and never mutates test semantics.
//
//   This is an ORCHESTRATOR/CONSUMER over the frozen TestModel (+ Coverage only for the one helper
//   that captures an in-memory plan into its persisted form). It introduces no new architectural
//   layer and redesigns nothing.

#pragma once

#include "coverage/coverage_model.h"
#include "testmodel/test_case.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace cdi::reporting {

// ---- Requirements registry population (M16 additive: requirements[] + requirement_ids) ---------
class RequirementsBuilder {
public:
    // Create one RequirementSpec per DISTINCT requirement_link text across all cases (source
    // "strategy"), assign stable ids (REQ-0001 in first-appearance order), and set each case's
    // requirement_ids. Idempotent: an existing requirement with the same text keeps its id.
    static void derive_from_cases(testmodel::TestProject& project);

    // Import external requirements from delimited text, one per line:
    //   external_key <sep> text <sep> importance <sep> asil
    // A line whose text matches an existing requirement MERGES (external_key/importance/asil/source);
    // otherwise a new REQ-#### is registered (source "import"). Blank lines and lines starting with
    // '#' are ignored. Returns the number of requirement lines processed.
    static std::size_t import_delimited(testmodel::TestProject& project, std::string_view text,
                                        char sep = '|');
};

// Capture an in-memory coverage plan (M13) into the persisted, self-describing project form.
void capture_coverage_plan(const coverage::CoveragePlan& plan, testmodel::TestProject& project);

// ---- Deterministic derived coverage (from persisted plan + fired ids; no engine re-run) --------
struct CoverageRollup {
    std::size_t statements = 0, statements_hit = 0;
    std::size_t decisions = 0, decisions_hit = 0;   // both outcomes fired
    std::size_t branches = 0, branches_hit = 0;     // each decision outcome + each case
    std::size_t conditions = 0, conditions_hit = 0; // both outcomes fired
    [[nodiscard]] double statement_pct() const { return statements ? 100.0*(double)statements_hit/(double)statements : 100.0; }
    [[nodiscard]] double decision_pct()  const { return decisions  ? 100.0*(double)decisions_hit /(double)decisions  : 100.0; }
    [[nodiscard]] double branch_pct()    const { return branches   ? 100.0*(double)branches_hit  /(double)branches   : 100.0; }
    [[nodiscard]] double condition_pct() const { return conditions ? 100.0*(double)conditions_hit/(double)conditions : 100.0; }
};

// Roll up coverage for a set of fired ids against the persisted plan.
[[nodiscard]] CoverageRollup rollup_coverage(const testmodel::CoveragePlanData& plan,
                                             const std::vector<std::uint32_t>& fired_ids);

// The union of coverage_blocks over the whole project, or over the tests of one requirement.
[[nodiscard]] std::vector<std::uint32_t> project_fired_ids(const testmodel::TestProject& project);
[[nodiscard]] std::vector<std::uint32_t> requirement_fired_ids(const testmodel::TestProject& project,
                                                               std::string_view req_id);

// Tests that trace to a requirement (by requirement_ids, falling back to requirement_links text).
[[nodiscard]] std::vector<const testmodel::TestCase*> tests_for_requirement(
    const testmodel::TestProject& project, const testmodel::RequirementSpec& req);

// Derived requirement verification status: "verified" | "failed" | "not-run" | "no-tests".
[[nodiscard]] std::string requirement_status(const testmodel::TestProject& project,
                                             const testmodel::RequirementSpec& req);

// ---- Reports (Markdown, generated solely from the persisted project) ---------------------------
struct ReportOptions {
    std::string title = "CanDoIt Certification Report";
};

// Requirement Traceability Matrix: Requirement x {tests, coverage%, oracle, latest result, regressions}.
[[nodiscard]] std::string traceability_matrix(const testmodel::TestProject& project);

// Full certification report: project summary + coverage roll-up + oracle provenance + per-requirement
// evidence (tests, coverage, oracle, execution & regression history) + honest evidence caveats.
[[nodiscard]] std::string certification_report(const testmodel::TestProject& project,
                                               const ReportOptions& opt = {});

}  // namespace cdi::reporting
