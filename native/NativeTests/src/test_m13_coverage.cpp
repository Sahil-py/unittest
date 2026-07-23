//==============================================================================
// M13 source-level coverage instrumentation - instrument a CUT, run the coverage-enabled
// harness on the host, and measure statement/branch/decision/condition coverage. Probes are
// plain C (survive TASKING ctc).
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
#include "semantic/analyzer.h"
#include "strategy/strategy_engine.h"
#include "testmodel/builder.h"
#include "testmodel/host_backend.h"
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
using namespace cdi::strategy;
using namespace cdi::coverage;
using namespace cdi::testmodel;
using cdi::profile::TASKINGProfile;

namespace {

bool contains(const std::string& h, const std::string& n) { return h.find(n) != std::string::npos; }

struct Cov {
    SourceManager sm; DiagnosticSink d;
    std::unique_ptr<Arena> arena = std::make_unique<Arena>();
    SemanticModel sema; ProgramModel prog;
    TASKINGProfile profile;
    FileId file{};
    FunctionInfo* cut = nullptr;
    TestProject proj;
    CoveragePlan plan;
    std::string harness;
    bool ok = false;

    void run(std::string_view src, std::string_view cut_name) {
        file = sm.add_virtual_file("cut.c", std::string(src));
        Preprocessor pp(sm, &profile, d); pp.seed_predefined(); (void)pp.set_main_file(file);
        std::vector<Token> toks = pp.run();
        Parser parser(toks, &profile, *arena, d);
        Decl* tu = parser.parse_translation_unit();
        Analyzer az(&profile, d); az.analyze(tu, sema);
        ProgramAnalyzer pa(sema); pa.analyze(tu, prog);
        for (auto& f : prog.functions) if (f.sym && f.sym->name == cut_name) cut = &f;
        if (!cut || !cut->decl || !cut->decl->body) return;

        StrategyEngine eng(sema, prog); StrategyStats st{};
        TestPlan tp = eng.analyze(*cut, st);
        TestProjectBuilder b(sema, prog, &profile);
        proj = b.build(*cut, tp, src);

        // Instrument the CUT source and swap it into the project; enable coverage.
        Instrumentor inst;
        std::string instrumented = inst.instrument(src, cut->decl->body, sm, file, plan);
        REQUIRE(!proj.cuts.empty());
        proj.cuts[0].source = instrumented;
        proj.coverage_enabled = true;

        cdi::generation::HarnessGenerator hg(sema, prog, &profile);
        std::string runtime = hg.generate_runtime_header() + generate_coverage_runtime();
        harness = render_suite(proj, hg.generate_compat_header(), runtime);
        ok = true;
    }
};

void test_instrumentation_is_valid_c() {
    TEST("M13: instrumented CUT + coverage runtime compile and run on the host");
    HostMsvcBackend backend;
    if (!backend.available()) { std::printf("  [host backend unavailable; SKIP]\n"); CHECK(true); return; }
    Cov c; c.run(
        "extern int g_out;\n"
        "int svc_read(int id);\n"
        "int classify(int speed, int mode){\n"
        "    g_out = mode;\n"
        "    if (speed > 100) return svc_read(mode) + 1;\n"
        "    if (speed < 0) return -1;\n"
        "    return 0;\n"
        "}\n", "classify");
    REQUIRE(c.ok);
    // The instrumentation inserted decision + statement probes.
    CHECK(contains(c.harness, "cdi_dec("));
    CHECK(contains(c.harness, "cdi_cov_mark("));
    CHECK(c.plan.decisions.size() == 2);      // speed>100 and speed<0

    ExecutionResult r = backend.run(c.harness);
    if (!r.ran) std::printf("  [failed]\n%s\n%s\n", r.compile_log.substr(0,1500).c_str(), r.stdout_text.substr(0,600).c_str());
    CHECK(r.compiled);
    CHECK(r.ran);
    CHECK(r.total_tests == r.passed_tests);   // instrumentation must not change test outcomes
    CHECK(contains(r.stdout_text, "CDI_COV"));
}

void test_coverage_measured() {
    TEST("M13: statement/branch/decision coverage is measured and high for the generated tests");
    HostMsvcBackend backend;
    if (!backend.available()) { std::printf("  [host backend unavailable; SKIP]\n"); CHECK(true); return; }
    Cov c; c.run(
        "int limit(int speed){\n"
        "    if (speed > 100) return 2;\n"
        "    if (speed < 0) return 0;\n"
        "    return 1;\n"
        "}\n", "limit");
    REQUIRE(c.ok);
    ExecutionResult r = backend.run(c.harness);
    REQUIRE(r.ran);

    CoverageResult cov = parse_coverage(r.stdout_text);
    CoverageSummary sum = summarize(c.plan, cov.aggregate);
    std::printf("  coverage: stmt %.0f%% (%zu/%zu) decision %.0f%% (%zu/%zu) branch %.0f%%\n",
                sum.statement_pct(), sum.statements_hit, sum.statements,
                sum.decision_pct(), sum.decisions_hit, sum.decisions, sum.branch_pct());
    // Boundary tests {99,100,101} and {-1,0,1} drive both sides of each decision.
    CHECK(sum.decisions == 2);
    CHECK(sum.decision_pct() >= 100.0);      // both decisions taken true AND false
    CHECK(sum.statement_pct() >= 50.0);
    // Per-test coverage is attributable (each test reported its own fired ids).
    CHECK(cov.per_test.size() >= 3);

    // Attach per-test coverage to each TestCase and confirm it PERSISTS with the model.
    for (auto& tc : c.proj.cases) {
        auto it = cov.per_test.find(tc.name);
        if (it != cov.per_test.end()) tc.coverage.covered_blocks = it->second;
    }
    std::string doc = cdi::testmodel::serialize(c.proj);
    cdi::testmodel::TestProject loaded; std::string err;
    REQUIRE(cdi::testmodel::deserialize(doc, loaded, err));
    bool cov_persisted = false;
    for (auto& tc : loaded.cases) if (!tc.coverage.covered_blocks.empty()) cov_persisted = true;
    CHECK(cov_persisted);
}

void test_condition_coverage_for_compound_decisions() {
    TEST("M13: compound conditions (&&/||) get per-condition coverage points");
    Cov c; c.run(
        "int gate(int x, int y){\n"
        "    if (x > 0 && y > 0) return 1;\n"
        "    return 0;\n"
        "}\n", "gate");
    REQUIRE(c.ok);
    // Two atoms in `x > 0 && y > 0` -> two condition points.
    CHECK(c.plan.conditions.size() == 2);
    CHECK(contains(c.harness, "cdi_cond("));
}

void test_more_tests_cover_more() {
    TEST("M13: coverage is monotonic - a single test covers no more than the full suite");
    HostMsvcBackend backend;
    if (!backend.available()) { std::printf("  [host backend unavailable; SKIP]\n"); CHECK(true); return; }
    Cov c; c.run(
        "int sign(int x){ if (x > 0) return 1; if (x < 0) return -1; return 0; }\n", "sign");
    REQUIRE(c.ok);
    ExecutionResult r = backend.run(c.harness);
    REQUIRE(r.ran);
    CoverageResult cov = parse_coverage(r.stdout_text);

    // A single test's fired set is a subset of the aggregate.
    REQUIRE(!cov.per_test.empty());
    CoverageSummary agg = summarize(c.plan, cov.aggregate);
    for (const auto& [name, ids] : cov.per_test) {
        CoverageSummary one = summarize(c.plan, ids);
        CHECK(one.statements_hit <= agg.statements_hit);
        CHECK(one.decisions_hit <= agg.decisions_hit);
    }
    CHECK(agg.statements_hit > 0);
}

void test_declaration_probe_lands_on_its_own_line() {
    TEST("M13: a declaration-with-initializer is probed on ITS line, not the next statement's");

    // Line 2 is the declaration; line 3 the return. The declaration's statement probe must carry
    // line 2 - otherwise its line shows permanently unpainted while line 3 carries two probes.
    Cov c;
    c.run("int f(int x){\n"      // line 1
          "  int y = x + 1;\n"   // line 2  (declaration with initializer)
          "  return y;\n"        // line 3
          "}\n", "f");
    REQUIRE(c.ok);

    int decl_line = 0, return_line_stmts = 0;
    for (const auto& pt : c.plan.points) {
        if (pt.kind != PointKind::Statement) continue;
        if (pt.line == 2) decl_line = 2;
        if (pt.line == 3) ++return_line_stmts;
    }
    CHECK(decl_line == 2);            // the declaration got a probe on line 2
    CHECK(return_line_stmts == 1);    // line 3 has exactly one, not the declaration's as well
}

}  // namespace

void run_m13_coverage_tests() {
    test_instrumentation_is_valid_c();
    test_coverage_measured();
    test_condition_coverage_for_compound_decisions();
    test_more_tests_cover_more();
    test_declaration_probe_lands_on_its_own_line();
}
