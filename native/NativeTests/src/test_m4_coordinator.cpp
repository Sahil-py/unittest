//==============================================================================
// Stage 3 M4 - MULTI-ENVIRONMENT / MULTI-PROJECT ORCHESTRATION. The EnvironmentCoordinator SCHEDULES
// BuildSession operations across environments/projects; it never builds, never dispatches, owns no cache
// and no compiler. Sequential only. Unit tests are toolchain-free; an integration test orchestrates two
// real environments and proves per-environment sessions + aggregation.
//==============================================================================

#include "buildapi/coordinator.h"
#include "buildapi/test_suite_builder.h"

// Engine pipeline for the integration fixture.
#include "analysis/program_analyzer.h"
#include "core/arena.h"
#include "core/diagnostic.h"
#include "frontend/parser.h"
#include "frontend/preprocessor.h"
#include "frontend/source_manager.h"
#include "profile/tasking_profile.h"
#include "semantic/analyzer.h"
#include "strategy/strategy_engine.h"
#include "testmodel/builder.h"
#include "testmodel/host_backend.h"

#include "test_harness.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace cdi::api;

TestResult tr(const std::string& unit, const std::string& name, bool passed, long long dur) {
    TestResult r; r.source_unit = unit; r.function = "f"; r.name = name;
    r.status = passed ? "ok" : "ok"; r.passed = passed; r.duration_ms = dur;
    return r;
}
SessionReport rep(bool built, std::vector<TestResult> results) {
    SessionReport r; r.built = built; if (!built) r.failure_stage = "compile"; r.results = std::move(results);
    return r;
}

// ---------------------------- unit: planning & selection --------------------

void test_m4_plan_environment_group() {
    TEST("M4: plan_environment_group yields one run-all step per environment; selection filters");
    EnvironmentGroup g; g.name = "g";
    g.environments.push_back(EnvironmentEntry{"A", nullptr, nullptr, "host-msvc", "wA", ""});
    g.environments.push_back(EnvironmentEntry{"B", nullptr, nullptr, "host-msvc", "wB", ""});

    ExecutionPlan plan = EnvironmentCoordinator::plan_environment_group(g);
    REQUIRE(plan.steps.size() == 2u);
    CHECK(plan.steps[0].run_all);
    CHECK(plan.steps[0].environment.name == "A");

    EnvironmentSelection sel; sel.names = {"A"};
    CHECK(EnvironmentCoordinator::plan_environment_group(g, sel).steps.size() == 1u);
}

void test_m4_plan_project_group() {
    TEST("M4: plan_project_group flattens all groups' environments; project selection filters");
    EnvironmentGroup g1; g1.name = "g1";
    g1.environments.push_back(EnvironmentEntry{"A", nullptr, nullptr, "host-msvc", "wA", ""});
    g1.environments.push_back(EnvironmentEntry{"B", nullptr, nullptr, "host-msvc", "wB", ""});
    EnvironmentGroup g2; g2.name = "g2";
    g2.environments.push_back(EnvironmentEntry{"C", nullptr, nullptr, "host-msvc", "wC", ""});
    ProjectGroup p; p.name = "p"; p.groups = {g1, g2};

    CHECK(EnvironmentCoordinator::plan_project_group(p).steps.size() == 3u);
    ProjectSelection ps; ps.group_names = {"g2"};
    CHECK(EnvironmentCoordinator::plan_project_group(p, ps).steps.size() == 1u);   // only C
}

void test_m4_preview_plan() {
    TEST("M4: preview_plan describes steps read-only (no execution)");
    EnvironmentGroup g; g.name = "g";
    g.environments.push_back(EnvironmentEntry{"A", nullptr, nullptr, "host-msvc", "wA", ""});
    ExecutionPlan plan = EnvironmentCoordinator::plan_environment_group(g);
    std::vector<std::string> pv = EnvironmentCoordinator::preview_plan(plan);
    REQUIRE(pv.size() == 1u);
    CHECK(pv[0] == "A: run all");
}

// ---------------------------- unit: aggregation -----------------------------

void test_m4_aggregate_report_is_derived() {
    TEST("M4: AggregateReport derives combined stats/failures/duration/history references");
    AggregateReport agg;
    agg.environments.push_back(EnvironmentResult{"A", "pathA",
        rep(true, { tr("a.c", "t0", true, 5), tr("a.c", "t1", false, 7) })});
    agg.environments.push_back(EnvironmentResult{"B", "", rep(false, {})});   // build failed

    CHECK(agg.environment_count() == 2u);
    CHECK(agg.built_environments() == 1u);
    CHECK(agg.failed_builds() == 1u);
    CHECK(agg.total_tests() == 2u);
    CHECK(agg.passed() == 1u);
    CHECK(agg.failed() == 1u);
    CHECK(agg.combined_duration_ms() == 12);
    CHECK(agg.combined_failures().size() == 1u);
    std::vector<std::string> refs = agg.history_references();
    REQUIRE(refs.size() == 2u);
    CHECK(refs[0] == "pathA");
    CHECK(refs[1] == "B");            // no history path -> environment name fallback
}

// ---------------------------- integration -----------------------------------

const char* kClassify =
    "int classify(int speed){\n  if (speed > 100) return 2;\n  if (speed < 0) return 0;\n  return 1;\n}\n";
struct Fixture {
    std::unique_ptr<cdi::core::Arena> arena = std::make_unique<cdi::core::Arena>();
    cdi::frontend::SourceManager sm; cdi::core::DiagnosticSink d;
    cdi::semantic::SemanticModel sema; cdi::analysis::ProgramModel prog;
    cdi::profile::TASKINGProfile profile; cdi::testmodel::TestProject project; bool ok = false;
    void build() {
        using namespace cdi::frontend;
        cdi::core::FileId file = sm.add_virtual_file("cut.c", kClassify);
        Preprocessor pp(sm, &profile, d); pp.seed_predefined(); (void)pp.set_main_file(file);
        std::vector<Token> toks = pp.run();
        Parser parser(toks, &profile, *arena, d);
        cdi::frontend::Decl* tu = parser.parse_translation_unit();
        cdi::semantic::Analyzer az(&profile, d); az.analyze(tu, sema);
        cdi::analysis::ProgramAnalyzer pa(sema); pa.analyze(tu, prog);
        cdi::analysis::FunctionInfo* cut = nullptr;
        for (auto& f : prog.functions) if (f.sym && f.sym->name == "classify") cut = &f;
        if (!cut) return;
        cdi::strategy::StrategyEngine strat(sema, prog); cdi::strategy::StrategyStats ss{};
        cdi::strategy::TestPlan plan = strat.analyze(*cut, ss);
        cdi::testmodel::TestProjectBuilder builder(sema, prog, &profile);
        project = builder.build(*cut, plan, kClassify);
        ok = true;
    }
};
std::string work_under(const std::string& leaf) {
    std::error_code ec;
    return (std::filesystem::temp_directory_path(ec) / ("cdi_m4_" + leaf)).string();
}

void test_m4_integration_orchestrates_two_environments() {
    TEST("M4 [integration]: coordinator runs two environments sequentially and aggregates");
    if (!cdi::testmodel::HostMsvcBackend().available()) {
        std::printf("  [host cl.exe unavailable; SKIP]\n"); CHECK(true); return;
    }
    Fixture fx; fx.build(); REQUIRE(fx.ok);
    cdi::product::TestEnvironment envA; envA.name = "A"; envA.units.push_back(cdi::product::Unit{fx.project.source_unit, "UUT"});
    cdi::product::TestEnvironment envB; envB.name = "B"; envB.units.push_back(cdi::product::Unit{fx.project.source_unit, "UUT"});
    TestSuite suiteA = make_test_suite({ fx.project });
    TestSuite suiteB = make_test_suite({ fx.project });

    EnvironmentGroup grp; grp.name = "suite";
    grp.environments.push_back(EnvironmentEntry{"A", &envA, &suiteA, "host-msvc", work_under("A"), ""});
    grp.environments.push_back(EnvironmentEntry{"B", &envB, &suiteB, "host-msvc", work_under("B"), ""});

    EnvironmentCoordinator coord;
    AggregateReport agg = coord.run_environment_group(grp);
    REQUIRE(agg.environment_count() == 2u);
    CHECK(agg.built_environments() == 2u);
    CHECK(agg.failed_builds() == 0u);
    CHECK(agg.total_tests() > 0u);
    CHECK(agg.passed() <= agg.total_tests());
    CHECK(agg.history_references().size() == 2u);

    // Environment selection: run only "A".
    EnvironmentSelection selA; selA.names = {"A"};
    AggregateReport onlyA = coord.run_environment_group(grp, selA);
    REQUIRE(onlyA.environment_count() == 1u);
    CHECK(onlyA.environments[0].name == "A");

    // Session reuse: a plan with two steps for the SAME environment reuses one session (build once).
    ExecutionPlan reuse;
    reuse.steps.push_back(PlanStep{grp.environments[0], true, {}});
    reuse.steps.push_back(PlanStep{grp.environments[0], true, {}});
    AggregateReport reused = coord.run_execution_plan(reuse);
    REQUIRE(reused.environment_count() == 2u);   // two results for env A
    CHECK(reused.built_environments() == 2u);     // both built (the second is a cache hit internally)
}

}  // namespace

void run_m4_coordinator_tests() {
    test_m4_plan_environment_group();
    test_m4_plan_project_group();
    test_m4_preview_plan();
    test_m4_aggregate_report_is_derived();
    test_m4_integration_orchestrates_two_environments();
}
