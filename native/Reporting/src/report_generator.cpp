#include "reporting/reporting.h"

#include <cstdio>
#include <map>
#include <set>
#include <string>

namespace cdi::reporting {

using testmodel::TestProject;
using testmodel::TestCase;
using testmodel::RequirementSpec;
using testmodel::OracleSpec;
using testmodel::ExecutionRecord;

namespace {

std::string pct(double v) {
    char b[16]; std::snprintf(b, sizeof b, "%.1f%%", v); return std::string(b);
}
std::string dash(const std::string& s) { return s.empty() ? "-" : s; }

// Distinct oracle kinds present among a set of tests, as a compact label.
std::string oracle_label(const std::vector<const TestCase*>& tests) {
    std::set<std::string> kinds;
    for (const TestCase* c : tests) kinds.insert(testmodel::to_string(c->oracle.kind));
    if (kinds.empty()) return "-";
    std::string s;
    for (const auto& k : kinds) s += (s.empty() ? "" : ", ") + k;
    return s;
}

std::size_t regressions_of(const std::vector<const TestCase*>& tests) {
    std::size_t n = 0;
    for (const TestCase* c : tests)
        for (const auto& h : c->history) if (h.is_regression) ++n;
    return n;
}

// The latest execution record of a test (last appended), or nullptr.
const ExecutionRecord* latest(const TestCase& c) {
    return c.history.empty() ? nullptr : &c.history.back();
}

}  // namespace

std::string traceability_matrix(const TestProject& project) {
    std::string s = "## Requirement Traceability Matrix\n\n";
    if (project.requirements.empty()) {
        s += "_No requirements registered. Run RequirementsBuilder::derive_from_cases (and/or "
             "import_delimited) before reporting._\n";
        return s;
    }
    const bool have_plan = !project.coverage_plan.empty();
    s += "| Requirement | Text | Imp | ASIL | Tests | Coverage (stmt/branch) | Oracle | Status | Regr |\n";
    s += "|---|---|---|---|---:|---|---|---|---:|\n";
    for (const auto& r : project.requirements) {
        auto tests = tests_for_requirement(project, r);
        std::string cov = "-";
        if (have_plan) {
            CoverageRollup rr = rollup_coverage(project.coverage_plan, requirement_fired_ids(project, r.id));
            cov = pct(rr.statement_pct()) + " / " + pct(rr.branch_pct());
        }
        s += "| " + r.id + " | " + dash(r.text) + " | " + dash(r.importance) + " | " + dash(r.asil) +
             " | " + std::to_string(tests.size()) + " | " + cov + " | " + oracle_label(tests) +
             " | " + requirement_status(project, r) + " | " + std::to_string(regressions_of(tests)) + " |\n";
    }
    return s;
}

std::string certification_report(const TestProject& project, const ReportOptions& opt) {
    std::string s = "# " + opt.title + "\n\n";

    // --- Project identity ---
    s += "**Project:** " + dash(project.name) + "  \n";
    s += "**Translation unit:** " + dash(project.source_unit) + "  \n";
    s += "**Compiler profile:** " + dash(project.profile_id) + "  \n";
    s += "**Schema version:** " + std::to_string(project.schema_version) + "  \n\n";
    s += "_Generated solely from the persisted TestModel plus deterministic derived calculations "
         "(coverage roll-ups from the persisted coverage plan and fired ids; requirement status "
         "from last results; regression counts from execution history)._\n\n";

    // --- Summary ---
    std::size_t pass = 0, fail = 0, other = 0, regr = 0;
    for (const auto& c : project.cases) {
        using R = ExecutionRecord::Result;
        if (c.last_result == R::Pass) ++pass;
        else if (c.last_result == R::Fail) ++fail;
        else ++other;
        for (const auto& h : c.history) if (h.is_regression) ++regr;
    }
    CoverageRollup overall = rollup_coverage(project.coverage_plan, project_fired_ids(project));

    s += "## Summary\n\n";
    s += "| Metric | Value |\n|---|---|\n";
    s += "| Requirements | " + std::to_string(project.requirements.size()) + " |\n";
    s += "| Test cases | " + std::to_string(project.cases.size()) + " |\n";
    s += "| Latest results | " + std::to_string(pass) + " pass, " + std::to_string(fail) +
         " fail, " + std::to_string(other) + " not-run/other |\n";
    s += "| Regressions on record | " + std::to_string(regr) + " |\n";
    if (!project.coverage_plan.empty()) {
        s += "| Statement coverage | " + pct(overall.statement_pct()) + " (" +
             std::to_string(overall.statements_hit) + "/" + std::to_string(overall.statements) + ") |\n";
        s += "| Decision coverage | " + pct(overall.decision_pct()) + " (" +
             std::to_string(overall.decisions_hit) + "/" + std::to_string(overall.decisions) + ") |\n";
        s += "| Branch coverage | " + pct(overall.branch_pct()) + " (" +
             std::to_string(overall.branches_hit) + "/" + std::to_string(overall.branches) + ") |\n";
        s += "| Condition coverage | " + pct(overall.condition_pct()) + " (" +
             std::to_string(overall.conditions_hit) + "/" + std::to_string(overall.conditions) + ") |\n";
    } else {
        s += "| Coverage | not instrumented (no persisted coverage plan) |\n";
    }
    s += "\n";

    // --- Oracle provenance (the Regression vs Correctness distinction) ---
    std::map<std::string, std::size_t> by_class, by_kind;
    for (const auto& c : project.cases) {
        ++by_class[testmodel::to_string(c.oracle.classification)];
        ++by_kind[testmodel::to_string(c.oracle.kind)];
    }
    s += "## Oracle Provenance\n\n";
    s += "Classification (how the expected result is obtained) and Kind (what baseline backs it). A "
         "**golden** kind is a REGRESSION oracle (detects change from recorded behaviour); **user/"
         "specification** are CORRECTNESS oracles.\n\n";
    s += "| Oracle classification | Tests |\n|---|---:|\n";
    for (const auto& [k, n] : by_class) s += "| " + k + " | " + std::to_string(n) + " |\n";
    s += "\n| Oracle kind | Tests |\n|---|---:|\n";
    for (const auto& [k, n] : by_kind) s += "| " + k + " | " + std::to_string(n) + " |\n";
    s += "\n";

    // --- Traceability matrix ---
    s += traceability_matrix(project) + "\n";

    // --- Per-requirement evidence ---
    s += "## Requirement Evidence\n\n";
    if (project.requirements.empty()) s += "_No requirements registered._\n\n";
    for (const auto& r : project.requirements) {
        auto tests = tests_for_requirement(project, r);
        s += "### " + r.id + " - " + dash(r.text) + "\n\n";
        s += "- Source: " + dash(r.source);
        if (!r.external_key.empty()) s += " (external key: " + r.external_key + ")";
        s += "  \n- Importance: " + dash(r.importance) + " | ASIL: " + dash(r.asil) +
             " | Status: " + requirement_status(project, r) + "  \n";
        if (!project.coverage_plan.empty()) {
            CoverageRollup rr = rollup_coverage(project.coverage_plan, requirement_fired_ids(project, r.id));
            s += "- Coverage: statement " + pct(rr.statement_pct()) + ", branch " + pct(rr.branch_pct()) +
                 ", decision " + pct(rr.decision_pct()) + "  \n";
        }
        if (tests.empty()) { s += "- **No tests trace to this requirement.**\n\n"; continue; }
        s += "\n| Test | Category | Oracle | Latest result | Run | Regression |\n";
        s += "|---|---|---|---|---|---|\n";
        for (const TestCase* c : tests) {
            const ExecutionRecord* e = latest(*c);
            std::string res = e ? testmodel::to_string(e->result) : testmodel::to_string(c->last_result);
            std::string run = e ? dash(e->run_id) : "-";
            std::string rg = (e && e->is_regression) ? "yes" : "no";
            std::string orc = std::string(testmodel::to_string(c->oracle.classification)) + "/" +
                              testmodel::to_string(c->oracle.kind);
            s += "| " + c->name + " | " + dash(c->category) + " | " + orc + " | " + res + " | " +
                 run + " | " + rg + " |\n";
        }
        s += "\n";
    }

    // --- Evidence caveats (honest) ---
    std::set<std::string> backends;
    for (const auto& c : project.cases)
        for (const auto& h : c.history) if (!h.backend.empty()) backends.insert(h.backend);
    s += "## Evidence Caveats\n\n";
    std::string blist;
    for (const auto& b : backends) blist += (blist.empty() ? "" : ", ") + b;
    s += "- **Execution backend(s):** " + (blist.empty() ? std::string("none recorded") : blist) +
         ". Native TASKING (ctc) validation is a separate, license-gated milestone (M12); this "
         "report reflects the backend(s) that actually ran.\n";
    s += "- **Golden oracles are regression oracles**, not correctness oracles: they assert the code "
         "still behaves as recorded, not that the recorded behaviour is correct.\n";
    s += "- **Coverage is source-level**, derived from the persisted coverage plan and per-test fired "
         "ids; MC/DC independence is a documented future increment.\n";
    return s;
}

}  // namespace cdi::reporting
