//==============================================================================
// M16 Requirements Import, Evidence Management, Traceability & Certification Reporting.
// Reporting is a pure CONSUMER of the canonical TestModel: every report is produced from persisted
// data + deterministic derived calculations. Also proves the v1->v2 schema additions are backward
// compatible (a v1 document with none of the new fields still loads).
//==============================================================================

#include "analysis/program_analyzer.h"
#include "core/arena.h"
#include "core/diagnostic.h"
#include "coverage/coverage_report.h"
#include "coverage/instrumentor.h"
#include "frontend/parser.h"
#include "frontend/preprocessor.h"
#include "frontend/source_manager.h"
#include "generation/harness_generator.h"
#include "profile/tasking_profile.h"
#include "reporting/reporting.h"
#include "semantic/analyzer.h"
#include "strategy/strategy_engine.h"
#include "testmodel/builder.h"
#include "testmodel/host_backend.h"
#include "testmodel/oracle_engine.h"
#include "testmodel/renderer.h"
#include "testmodel/serialization.h"

#include "test_harness.h"

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

using namespace cdi::core;
using namespace cdi::frontend;
using namespace cdi::semantic;
using namespace cdi::analysis;
using namespace cdi::testmodel;
using namespace cdi::reporting;
using cdi::profile::TASKINGProfile;

namespace {

bool contains(const std::string& hay, const char* needle) { return hay.find(needle) != std::string::npos; }

//------------------------------------------------------------------------------
// 1. Backward compatibility: a v1 document (none of the M16 fields) still loads.
//------------------------------------------------------------------------------
void test_v1_document_still_loads() {
    TEST("M16: a pre-M16 (schema v1) project deserialises with defaulted new fields");
    const char* v1 =
        "{ \"schema_version\": 1, \"name\": \"legacy\", \"profile_id\": \"tasking\","
        "  \"source_unit\": \"cut.c\", \"coverage_enabled\": false,"
        "  \"cuts\": [], \"stub_sigs\": [], \"extern_globals\": [],"
        "  \"cases\": [ { \"id\": 1, \"name\": \"t1\", \"cut\": \"f\", \"category\": \"nominal\","
        "                 \"requirement_links\": [\"R one\"],"
        "                 \"history\": [ { \"backend\": \"host-msvc\", \"result\": \"pass\" } ] } ] }";
    TestProject p; std::string err;
    REQUIRE(deserialize(v1, p, err));
    CHECK(err.empty());
    CHECK(p.cases.size() == 1);
    CHECK(p.requirements.empty());                 // new field defaults
    CHECK(p.coverage_plan.empty());                // new field defaults
    CHECK(p.cases[0].requirement_ids.empty());     // new field defaults
    REQUIRE(p.cases[0].history.size() == 1);
    CHECK(p.cases[0].history[0].run_id.empty());   // new field defaults
    CHECK(p.cases[0].history[0].is_regression == false);
    CHECK(p.schema_version == kCurrentSchemaVersion);   // stamped forward
}

//------------------------------------------------------------------------------
// 2. Round-trip every new field through serialize -> deserialize.
//------------------------------------------------------------------------------
void test_new_fields_round_trip() {
    TEST("M16: requirements, requirement_ids, coverage_plan, run/regression/metadata round-trip");
    TestProject p; p.name = "rt"; p.source_unit = "cut.c";
    p.requirements.push_back(RequirementSpec{"REQ-0001", "R one", "import", "high", "B", "", "EXT-9"});
    p.coverage_plan.points.push_back(CoveragePointDef{5, "statement", 12, "x=1"});
    p.coverage_plan.decisions.push_back(CoverageDecisionDef{6, 7, 13, "x > 0"});
    p.coverage_plan.conditions.push_back(CoverageConditionDef{8, 9, 13});
    TestCase c; c.id = 1; c.name = "t1"; c.cut = "f"; c.category = "branch";
    c.requirement_ids.push_back("REQ-0001");
    c.coverage.covered_blocks = {5, 6};
    ExecutionRecord r; r.backend = "host-msvc"; r.result = ExecutionRecord::Result::Pass;
    r.run_id = "run-7"; r.is_regression = true; r.metadata.emplace_back("cycles", "1234");
    c.history.push_back(r);
    p.cases.push_back(c);

    std::string text = serialize(p);
    TestProject q; std::string err;
    REQUIRE(deserialize(text, q, err)); CHECK(err.empty());
    REQUIRE(q.requirements.size() == 1);
    CHECK(q.requirements[0].id == "REQ-0001");
    CHECK(q.requirements[0].external_key == "EXT-9");
    CHECK(q.requirements[0].asil == "B");
    REQUIRE(q.coverage_plan.points.size() == 1);
    CHECK(q.coverage_plan.points[0].kind == "statement");
    REQUIRE(q.coverage_plan.decisions.size() == 1);
    CHECK(q.coverage_plan.decisions[0].condition == "x > 0");
    REQUIRE(q.cases.size() == 1);
    CHECK(q.cases[0].requirement_ids.size() == 1 && q.cases[0].requirement_ids[0] == "REQ-0001");
    REQUIRE(q.cases[0].history.size() == 1);
    CHECK(q.cases[0].history[0].run_id == "run-7");
    CHECK(q.cases[0].history[0].is_regression == true);
    REQUIRE(q.cases[0].history[0].metadata.size() == 1);
    CHECK(q.cases[0].history[0].metadata[0].first == "cycles");
    CHECK(q.cases[0].history[0].metadata[0].second == "1234");
}

//------------------------------------------------------------------------------
// 3. Requirements registry: derive stable ids from links; idempotent.
//------------------------------------------------------------------------------
void test_derive_requirements() {
    TEST("M16: derive_from_cases assigns stable requirement ids and links tests, idempotently");
    TestProject p;
    TestCase a; a.id = 1; a.name = "a"; a.requirement_links = {"R alpha", "R beta"};
    TestCase b; b.id = 2; b.name = "b"; b.requirement_links = {"R alpha"};   // shares R alpha
    p.cases = {a, b};

    RequirementsBuilder::derive_from_cases(p);
    CHECK(p.requirements.size() == 2);                       // alpha, beta (alpha not duplicated)
    CHECK(p.requirements[0].id == "REQ-0001");
    CHECK(p.requirements[1].id == "REQ-0002");
    CHECK(p.cases[0].requirement_ids.size() == 2);
    CHECK(p.cases[1].requirement_ids.size() == 1);
    CHECK(p.cases[1].requirement_ids[0] == "REQ-0001");      // same id as shared link

    RequirementsBuilder::derive_from_cases(p);               // idempotent
    CHECK(p.requirements.size() == 2);
}

//------------------------------------------------------------------------------
// 4. Requirements import: merge by text, add new.
//------------------------------------------------------------------------------
void test_import_requirements() {
    TEST("M16: import_delimited merges external attributes and registers new requirements");
    TestProject p;
    TestCase a; a.id = 1; a.name = "a"; a.requirement_links = {"R alpha"};
    p.cases = {a};
    RequirementsBuilder::derive_from_cases(p);   // REQ-0001 = "R alpha", source strategy

    const char* csv =
        "# ext_key | text | importance | asil\n"
        "EXT-1 | R alpha | high | D\n"          // merges onto REQ-0001
        "EXT-2 | R gamma | medium | B\n";       // new requirement
    std::size_t n = RequirementsBuilder::import_delimited(p, csv);
    CHECK(n == 2);
    const RequirementSpec* alpha = p.find_requirement("REQ-0001");
    REQUIRE(alpha);
    CHECK(alpha->external_key == "EXT-1");
    CHECK(alpha->importance == "high");
    CHECK(alpha->asil == "D");
    CHECK(alpha->source == "strategy+import");
    CHECK(p.requirements.size() == 2);           // gamma added
    CHECK(p.requirements[1].text == "R gamma");
    CHECK(p.requirements[1].source == "import");
}

//------------------------------------------------------------------------------
// 5. Deterministic coverage roll-up from the persisted plan.
//------------------------------------------------------------------------------
void test_coverage_rollup() {
    TEST("M16: rollup_coverage derives statement/decision/branch from persisted plan + fired ids");
    CoveragePlanData plan;
    plan.points.push_back(CoveragePointDef{1, "statement", 1, ""});
    plan.points.push_back(CoveragePointDef{2, "statement", 2, ""});
    plan.decisions.push_back(CoverageDecisionDef{10, 11, 1, "x > 0"});   // outcomes 10(true),11(false)

    CoverageRollup full = rollup_coverage(plan, {1, 2, 10, 11});
    CHECK(full.statements == 2 && full.statements_hit == 2);
    CHECK(full.decisions == 1 && full.decisions_hit == 1);               // both outcomes fired
    CHECK(full.branches == 2 && full.branches_hit == 2);

    CoverageRollup partial = rollup_coverage(plan, {1, 10});             // one stmt, one outcome
    CHECK(partial.statements_hit == 1);
    CHECK(partial.decisions_hit == 0);                                   // only one outcome -> not covered
    CHECK(partial.branches_hit == 1);
}

//------------------------------------------------------------------------------
// 6. End-to-end: full pipeline -> serialize -> RELOAD -> report from persisted data only.
//------------------------------------------------------------------------------
const char* kClassify =
    "int classify(int speed){\n"
    "    if (speed > 100) return 2;\n"
    "    if (speed < 0) return 0;\n"
    "    return 1;\n"
    "}\n";

void test_report_from_reloaded_project() {
    TEST("M16: certification report + traceability matrix are produced from a RELOADED project");
    HostMsvcBackend backend;
    if (!backend.available()) { std::printf("  [host backend unavailable; SKIP]\n"); CHECK(true); return; }

    // --- Build the full pipeline in memory ---
    SourceManager sm; DiagnosticSink d; auto arena = std::make_unique<Arena>();
    SemanticModel sema; ProgramModel prog; TASKINGProfile profile;
    FileId file = sm.add_virtual_file("cut.c", kClassify);
    Preprocessor pp(sm, &profile, d); pp.seed_predefined(); (void)pp.set_main_file(file);
    std::vector<Token> toks = pp.run();
    Parser parser(toks, &profile, *arena, d);
    Decl* tu = parser.parse_translation_unit();
    Analyzer az(&profile, d); az.analyze(tu, sema);
    ProgramAnalyzer pa(sema); pa.analyze(tu, prog);
    FunctionInfo* cut = nullptr;
    for (auto& f : prog.functions) if (f.sym && f.sym->name == "classify") cut = &f;
    REQUIRE(cut);

    cdi::strategy::StrategyEngine strat(sema, prog); cdi::strategy::StrategyStats ss{};
    cdi::strategy::TestPlan plan = strat.analyze(*cut, ss);
    TestProjectBuilder builder(sema, prog, &profile);
    TestProject project = builder.build(*cut, plan, kClassify);

    cdi::coverage::Instrumentor inst; cdi::coverage::CoveragePlan cplan;
    project.cuts[0].source = inst.instrument(kClassify, cut->decl->body, sm, file, cplan);
    project.coverage_enabled = true;
    capture_coverage_plan(cplan, project);   // persist the plan (self-describing evidence)

    cdi::generation::HarnessGenerator hg(sema, prog, &profile);
    std::string compat  = hg.generate_compat_header();
    std::string runtime = hg.generate_runtime_header() + cdi::coverage::generate_coverage_runtime();

    // Populate per-test coverage evidence.
    std::string harness = render_suite(project, compat, runtime);
    ExecutionResult run = backend.run(harness);
    REQUIRE(run.ran);
    cdi::coverage::CoverageResult cov = cdi::coverage::parse_coverage(run.stdout_text);
    for (auto& c : project.cases) {
        auto it = cov.per_test.find(c.name);
        if (it != cov.per_test.end()) c.coverage.covered_blocks = it->second;
    }

    // Oracle baseline + verification history (populates run_id / is_regression).
    OracleEngine oracle(backend, compat, runtime);
    REQUIRE(oracle.record_golden(project));
    VerificationReport vr = oracle.verify(project, "run-001");
    CHECK(vr.ran);
    CHECK(vr.regressions == 0);

    // Requirements registry + external import.
    RequirementsBuilder::derive_from_cases(project);
    RequirementsBuilder::import_delimited(project, "EXT-SPEED | classify handles a nominal in-range speed | high | B\n");
    REQUIRE(!project.requirements.empty());

    // --- Persist, then RELOAD, then report ONLY from the reloaded project ---
    std::string doc = serialize(project);
    TestProject reloaded; std::string err;
    REQUIRE(deserialize(doc, reloaded, err)); CHECK(err.empty());

    std::string matrix = traceability_matrix(reloaded);
    std::string report = certification_report(reloaded);

    std::printf("  reloaded: %zu tests, %zu requirements, coverage points %zu\n",
                reloaded.cases.size(), reloaded.requirements.size(), reloaded.coverage_plan.points.size());

    // Traceability matrix content.
    CHECK(contains(matrix, "Requirement Traceability Matrix"));
    CHECK(contains(matrix, "REQ-0001"));
    // Certification report content: identity, coverage, oracle provenance, evidence.
    CHECK(contains(report, "Certification Report"));
    CHECK(contains(report, "Statement coverage"));
    CHECK(contains(report, "Oracle Provenance"));
    CHECK(contains(report, "golden"));                 // golden baselines were recorded
    CHECK(contains(report, "Requirement Evidence"));
    CHECK(contains(report, "run-001"));                // execution history surfaced
    CHECK(contains(report, "host-msvc"));              // backend caveat

    // The report is self-describing: coverage was derived from the persisted plan (non-empty).
    CHECK(!reloaded.coverage_plan.empty());
    CoverageRollup rr = rollup_coverage(reloaded.coverage_plan, project_fired_ids(reloaded));
    std::printf("  derived coverage: stmt %.0f%%, branch %.0f%%, decision %.0f%%\n",
                rr.statement_pct(), rr.branch_pct(), rr.decision_pct());
    CHECK(rr.statements > 0);
    CHECK(rr.statement_pct() > 0.0);
}

}  // namespace

void run_m16_reporting_tests() {
    test_v1_document_still_loads();
    test_new_fields_round_trip();
    test_derive_requirements();
    test_import_requirements();
    test_coverage_rollup();
    test_report_from_reloaded_project();
}
