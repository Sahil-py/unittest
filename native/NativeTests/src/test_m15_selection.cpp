//==============================================================================
// M15 Verification-Aware Test Selection & Minimization - reduce the suite while PRESERVING
// verification value: coverage, requirement coverage, oracle diversity, regression baselines,
// and boundary tests. Every removed test has a recorded reason; every retained one is explained.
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
#include "selection/selection_engine.h"
#include "semantic/analyzer.h"
#include "strategy/strategy_engine.h"
#include "testmodel/builder.h"
#include "testmodel/host_backend.h"
#include "testmodel/oracle_engine.h"

#include "test_harness.h"

#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

using namespace cdi::core;
using namespace cdi::frontend;
using namespace cdi::semantic;
using namespace cdi::analysis;
using namespace cdi::selection;
using cdi::testmodel::HostMsvcBackend;
using cdi::testmodel::TestProject;
using cdi::testmodel::TestCase;
using cdi::testmodel::InputValue;
using cdi::testmodel::OracleEngine;
using cdi::profile::TASKINGProfile;

namespace {

// Builds an instrumented, coverage-enabled TestProject for a CUT, plus the coverage plan and the
// compat/runtime headers - everything SelectionEngine::minimize needs.
struct Env {
    SourceManager sm; DiagnosticSink d;
    std::unique_ptr<Arena> arena = std::make_unique<Arena>();
    SemanticModel sema; ProgramModel prog;
    TASKINGProfile profile;
    FileId file{};
    FunctionInfo* cut = nullptr;

    TestProject project;
    cdi::coverage::CoveragePlan cplan;
    std::string compat, runtime;

    void build(std::string_view src, std::string_view name) {
        file = sm.add_virtual_file("cut.c", std::string(src));
        Preprocessor pp(sm, &profile, d); pp.seed_predefined(); (void)pp.set_main_file(file);
        std::vector<Token> toks = pp.run();
        Parser parser(toks, &profile, *arena, d);
        Decl* tu = parser.parse_translation_unit();
        Analyzer az(&profile, d); az.analyze(tu, sema);
        ProgramAnalyzer pa(sema); pa.analyze(tu, prog);
        for (auto& f : prog.functions) if (f.sym && f.sym->name == name) cut = &f;
        if (!cut) return;

        cdi::strategy::StrategyEngine strat(sema, prog);
        cdi::strategy::StrategyStats ss{};
        cdi::strategy::TestPlan plan = strat.analyze(*cut, ss);
        cdi::testmodel::TestProjectBuilder builder(sema, prog, &profile);
        project = builder.build(*cut, plan, src);

        cdi::coverage::Instrumentor inst;
        project.cuts[0].source = inst.instrument(src, cut->decl->body, sm, file, cplan);
        project.coverage_enabled = true;

        cdi::generation::HarnessGenerator hg(sema, prog, &profile);
        compat  = hg.generate_compat_header();
        runtime = hg.generate_runtime_header() + cdi::coverage::generate_coverage_runtime();
    }
};

const char* kClassify =
    "int classify(int speed){\n"
    "    if (speed > 100) return 2;\n"
    "    if (speed < 0) return 0;\n"
    "    return 1;\n"
    "}\n";

// Append a redundant equivalence-class test that lands on an already-covered path.
TestCase redundant_case(int id, const char* name, const char* value) {
    TestCase c;
    c.id = id; c.cut = "classify"; c.category = "equivalence-class"; c.name = name;
    c.requirement_links.push_back("classify handles a nominal in-range speed");
    c.inputs.push_back(InputValue{InputValue::Kind::Parameter, "speed", "int", value});
    return c;
}

void test_selection_reduces_while_preserving() {
    TEST("M15: minimization removes redundant tests while preserving all verification value");
    HostMsvcBackend backend;
    if (!backend.available()) { std::printf("  [host backend unavailable; SKIP]\n"); CHECK(true); return; }
    Env e; e.build(kClassify, "classify"); REQUIRE(e.cut);

    // Two deliberately redundant tests: both take the 'return 1' path already covered by others.
    int base = 0; for (auto& c : e.project.cases) base = std::max(base, c.id);
    e.project.cases.push_back(redundant_case(base + 1, "test_dup_speed_50", "50"));
    e.project.cases.push_back(redundant_case(base + 2, "test_dup_speed_60", "60"));

    // Record which boundary tests exist BEFORE - they must all survive.
    std::vector<std::string> boundary_before;
    for (const auto& c : e.project.cases)
        if (c.category == "boundary" || c.category == "null-handling" || c.category == "error-path")
            boundary_before.push_back(c.name);

    SelectionEngine eng(e.sema, e.prog, &e.profile, backend);
    SelectionResult r = eng.minimize(e.project, e.cplan, e.compat, e.runtime);

    std::printf("  original=%zu final=%zu removed=%zu | cov %.0f%%->%.0f%% stmt, %.0f%%->%.0f%% branch | reqs %zu->%zu\n",
                r.original_size, r.final_size, r.removed.size(),
                r.coverage_before.statement_pct(), r.coverage_after.statement_pct(),
                r.coverage_before.branch_pct(), r.coverage_after.branch_pct(),
                r.requirements_before, r.requirements_after);
    std::printf("  stop: %s\n", r.stop_reason.c_str());

    CHECK(r.ran);
    CHECK(r.final_size < r.original_size);            // it actually reduced the suite
    CHECK(r.removed.size() >= 2);                     // at least the two redundant tests
    CHECK(r.coverage_preserved);                      // no coverage lost
    CHECK(r.requirements_preserved);                  // every requirement still linked
    CHECK(r.oracle_preserved);                        // oracle diversity intact
    // Every removed test has a recorded reason; every retained one is explained.
    for (const auto& rem : r.removed) CHECK(!rem.reason.empty());
    for (const auto& ret : r.retained) CHECK(!ret.why_kept.empty());

    // No boundary/robustness test was removed on branch-overlap grounds.
    for (const auto& bn : boundary_before) {
        bool still = std::any_of(e.project.cases.begin(), e.project.cases.end(),
                                 [&](const TestCase& c){ return c.name == bn; });
        CHECK(still);
    }
}

void test_selection_boundary_never_dropped_for_overlap() {
    TEST("M15: a boundary test is kept even when another test reaches the same branch");
    HostMsvcBackend backend;
    if (!backend.available()) { std::printf("  [host backend unavailable; SKIP]\n"); CHECK(true); return; }
    Env e; e.build(kClassify, "classify"); REQUIRE(e.cut);

    // Force overlap: an equivalence test that duplicates the branch a boundary test already hits.
    int base = 0; for (auto& c : e.project.cases) base = std::max(base, c.id);
    e.project.cases.push_back(redundant_case(base + 1, "test_dup_overlap", "50"));

    std::size_t boundary_count_before = static_cast<std::size_t>(std::count_if(
        e.project.cases.begin(), e.project.cases.end(),
        [](const TestCase& c){ return c.category == "boundary"; }));

    SelectionEngine eng(e.sema, e.prog, &e.profile, backend);
    SelectionResult r = eng.minimize(e.project, e.cplan, e.compat, e.runtime);
    CHECK(r.ran);
    std::size_t boundary_count_after = static_cast<std::size_t>(std::count_if(
        e.project.cases.begin(), e.project.cases.end(),
        [](const TestCase& c){ return c.category == "boundary"; }));
    CHECK(boundary_count_after == boundary_count_before);   // no boundary test removed
    CHECK(r.coverage_preserved);
}

void test_selection_preserves_regression_baselines() {
    TEST("M15: recorded golden baselines are never dropped (regression capability preserved)");
    HostMsvcBackend backend;
    if (!backend.available()) { std::printf("  [host backend unavailable; SKIP]\n"); CHECK(true); return; }
    Env e; e.build(kClassify, "classify"); REQUIRE(e.cut);

    int base = 0; for (auto& c : e.project.cases) base = std::max(base, c.id);
    e.project.cases.push_back(redundant_case(base + 1, "test_dup_speed_50", "50"));

    // Give every test a golden baseline -> each is a distinct regression detector.
    OracleEngine oracle(backend, e.compat, e.runtime);
    REQUIRE(oracle.record_golden(e.project));
    std::size_t baselines_before = 0;
    for (const auto& c : e.project.cases)
        if (c.oracle.kind != cdi::testmodel::OracleSpec::Kind::None && c.oracle.has_expected_return)
            ++baselines_before;

    SelectionEngine eng(e.sema, e.prog, &e.profile, backend);
    SelectionResult r = eng.minimize(e.project, e.cplan, e.compat, e.runtime);
    std::printf("  baselines %zu->%zu, final=%zu, regression_preserved=%d\n",
                r.regression_baselines_before, r.regression_baselines_after, r.final_size,
                (int)r.regression_preserved);
    CHECK(r.ran);
    CHECK(r.regression_preserved);                                   // no distinct baseline lost
    CHECK(r.regression_baselines_after == r.regression_baselines_before);
    (void)baselines_before;
}

void test_selection_no_removal_when_all_unique() {
    TEST("M15: a suite with no redundancy loses no tests and reports so");
    HostMsvcBackend backend;
    if (!backend.available()) { std::printf("  [host backend unavailable; SKIP]\n"); CHECK(true); return; }
    Env e; e.build(kClassify, "classify"); REQUIRE(e.cut);

    // A minimal, genuinely non-redundant suite: each test drives a DISTINCT branch, has a distinct
    // requirement, and (after golden) a distinct baseline. Nothing here is removable.
    auto mk = [](int id, const char* nm, const char* val, const char* req) {
        TestCase c; c.id = id; c.cut = "classify"; c.category = "branch"; c.name = nm;
        c.requirement_links.push_back(req);
        c.inputs.push_back(InputValue{InputValue::Kind::Parameter, "speed", "int", val});
        return c;
    };
    e.project.cases.clear();
    e.project.cases.push_back(mk(1, "t_overspeed", "101", "classify reports overspeed above the limit"));
    e.project.cases.push_back(mk(2, "t_negative",  "-1",  "classify reports invalid for negative speed"));
    e.project.cases.push_back(mk(3, "t_normal",    "50",  "classify reports OK for an in-range speed"));

    OracleEngine oracle(backend, e.compat, e.runtime);
    REQUIRE(oracle.record_golden(e.project));   // each becomes a distinct regression baseline

    SelectionEngine eng(e.sema, e.prog, &e.profile, backend);
    std::size_t before = e.project.cases.size();
    SelectionResult r = eng.minimize(e.project, e.cplan, e.compat, e.runtime);
    std::printf("  before=%zu final=%zu removed=%zu\n", before, r.final_size, r.removed.size());
    CHECK(r.ran);
    CHECK(r.final_size == before);          // no test is redundant -> all preserved
    CHECK(r.removed.empty());
    CHECK(r.coverage_preserved && r.requirements_preserved && r.oracle_preserved && r.regression_preserved);
}

}  // namespace

void run_m15_selection_tests() {
    test_selection_reduces_while_preserving();
    test_selection_boundary_never_dropped_for_overlap();
    test_selection_preserves_regression_baselines();
    test_selection_no_removal_when_all_unique();
}
