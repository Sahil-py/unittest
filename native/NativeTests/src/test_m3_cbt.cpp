//==============================================================================
// Stage 3 M3 - CHANGE-BASED TESTING. Selection is a PURE function: DependencyGraph + ChangeSet + History
// -> TestSelection. It never builds, never executes, never mutates history, and contains no engine types.
// Unit tests are toolchain-free; an integration test feeds a CBT selection into BuildSession::run_selection.
//==============================================================================

#include "cbt/change_set.h"
#include "cbt/dependency_graph.h"
#include "cbt/selection.h"
#include "cbt/selection_engine.h"

#include "buildapi/build_session.h"
#include "buildapi/test_suite_builder.h"

#include "history/history_store.h"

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

using namespace cdi::cbt;

// Universe: a.c has {f/t0, f/t1}; b.c has {g/t0}. a.c depends on b.c.
const TestKey kA{"a.c", "f", "t0"};
const TestKey kB{"a.c", "f", "t1"};
const TestKey kC{"b.c", "g", "t0"};

DependencyGraph make_graph() {
    return DependencyGraph::Builder()
        .add_identity(kA).add_identity(kB).add_identity(kC)
        .add_dependency("a.c", "b.c")   // a.c depends on b.c => a change to b.c impacts a.c
        .build();
}

cdi::history::RunRecord run(const std::string& unit, const std::string& fn, const std::string& name,
                            bool passed) {
    cdi::history::RunRecord r; r.run_id = "s1"; r.source_unit = unit; r.function = fn; r.name = name;
    r.status = "ok"; r.passed = passed; r.duration_ms = 1;
    return r;
}

// History: a passed, b failed, c never executed.
cdi::history::HistoryStore make_history() {
    cdi::history::HistoryStore h;
    cdi::history::SessionRecord s; s.session_id = "s1"; s.overall_result = "failed"; s.built = true;
    s.runs.push_back(run("a.c", "f", "t0", true));
    s.runs.push_back(run("a.c", "f", "t1", false));
    h.append(std::move(s));
    return h;
}

bool has(const std::vector<TestKey>& v, const TestKey& k) {
    return std::find(v.begin(), v.end(), k) != v.end();
}

// ---------------------------- dependency graph ------------------------------

void test_m3_graph_impact_and_membership() {
    TEST("M3: dependency graph - identities_in and transitive impacted_units");
    DependencyGraph g = make_graph();
    CHECK(g.identities().size() == 3u);
    CHECK(g.identities_in({"a.c"}).size() == 2u);
    // a change to b.c impacts b.c AND a.c (which depends on it).
    std::vector<std::string> imp = g.impacted_units({"b.c"});
    CHECK(std::find(imp.begin(), imp.end(), "a.c") != imp.end());
    CHECK(std::find(imp.begin(), imp.end(), "b.c") != imp.end());
    // a change to a.c impacts only a.c (nothing depends on it).
    CHECK(g.impacted_units({"a.c"}).size() == 1u);
}

// ---------------------------- strategies ------------------------------------

void test_m3_strategy_run_all_and_changed() {
    TEST("M3: RunAll selects the universe; RunChanged selects identities in changed units");
    DependencyGraph g = make_graph();
    cdi::history::HistoryStore h = make_history();

    auto all = create_selection(g, ChangeSet{}, h, Strategy::RunAll);
    CHECK(all.selection.selected.size() == 3u);
    CHECK(all.selection.skipped.empty());

    ChangeSet cs; cs.changed_units = {"a.c"};
    auto changed = create_selection(g, cs, h, Strategy::RunChanged);
    CHECK(changed.selection.selected.size() == 2u);
    CHECK(has(changed.selection.selected, kA) && has(changed.selection.selected, kB));
    CHECK(changed.selection.skipped.size() == 1u);   // kC skipped
}

void test_m3_strategy_impacted() {
    TEST("M3: RunImpacted follows dependency edges (a change to b.c pulls in a.c's tests)");
    DependencyGraph g = make_graph();
    ChangeSet cs; cs.changed_units = {"b.c"};
    auto imp = create_selection(g, cs, make_history(), Strategy::RunImpacted);
    CHECK(imp.selection.selected.size() == 3u);   // b.c + impacted a.c => all three identities
}

void test_m3_strategy_failed_and_never() {
    TEST("M3: RunFailedLastTime and RunNeverExecuted read history (read-only)");
    DependencyGraph g = make_graph();
    cdi::history::HistoryStore h = make_history();

    auto failed = create_selection(g, ChangeSet{}, h, Strategy::RunFailedLastTime);
    CHECK(failed.selection.selected.size() == 1u);
    CHECK(has(failed.selection.selected, kB));   // b failed last time

    auto never = create_selection(g, ChangeSet{}, h, Strategy::RunNeverExecuted);
    CHECK(never.selection.selected.size() == 1u);
    CHECK(has(never.selection.selected, kC));    // c never executed
}

void test_m3_strategy_identity_function_custom() {
    TEST("M3: RunByIdentity / RunByFunction / RunCustom");
    DependencyGraph g = make_graph();
    cdi::history::HistoryStore h = make_history();

    ChangeSet byid; byid.changed_identities = { kA };
    CHECK(create_selection(g, byid, h, Strategy::RunByIdentity).selection.selected.size() == 1u);

    ChangeSet byfn; byfn.changed_functions = { {"a.c", "f"} };
    CHECK(create_selection(g, byfn, h, Strategy::RunByFunction).selection.selected.size() == 2u);

    auto custom = create_selection_custom(g, [](const TestKey& k) { return k.name == "t0"; });
    CHECK(custom.selection.selected.size() == 2u);   // a (t0) and c (t0)
}

void test_m3_strategies_compose() {
    TEST("M3: strategies compose by UNION (RunChanged + RunFailedLastTime)");
    DependencyGraph g = make_graph();
    ChangeSet cs; cs.changed_units = {"a.c"};   // -> {a, b}
    auto sel = create_selection(g, cs, make_history(),
                                std::vector<Strategy>{Strategy::RunChanged, Strategy::RunFailedLastTime});
    CHECK(sel.selection.selected.size() == 2u);   // {a,b} ∪ {b} = {a,b}
    CHECK(sel.strategy_used == "RunChanged+RunFailedLastTime");
}

// ---------------------------- policies --------------------------------------

void test_m3_policies() {
    TEST("M3: policies configure strategies (Conservative/Aggressive/Balanced/AlwaysRunSmoke)");
    DependencyGraph g = make_graph();
    cdi::history::HistoryStore h = make_history();

    CHECK(create_selection_policy(g, ChangeSet{}, h, Policy::Conservative).selection.selected.size() == 3u);

    ChangeSet chg; chg.changed_units = {"a.c"};
    CHECK(create_selection_policy(g, chg, h, Policy::Aggressive).selection.selected.size() == 2u);

    // Balanced with an EMPTY change set: impacted(∅)=∅ + failed(b) + never(c) => {b,c}.
    auto bal = create_selection_policy(g, ChangeSet{}, h, Policy::Balanced);
    CHECK(bal.selection.selected.size() == 2u);
    CHECK(bal.policy_used == "Balanced");

    // AlwaysRunSmoke adds the smoke unit's identities on top of Balanced: {b,c} ∪ a.c{a,b} = all.
    auto smoke = create_selection_policy(g, ChangeSet{}, h, Policy::AlwaysRunSmoke, {"a.c"});
    CHECK(smoke.selection.selected.size() == 3u);
}

// ---------------------------- explain / detect / determinism ----------------

void test_m3_explain_has_reasons() {
    TEST("M3: explain_selection reports per-test reasons and the strategy used");
    DependencyGraph g = make_graph();
    auto rep = explain_selection(g, ChangeSet{}, make_history(),
                                 std::vector<Strategy>{Strategy::RunFailedLastTime});
    REQUIRE(!rep.reasons.empty());
    CHECK(rep.reasons[0].strategy == std::string("RunFailedLastTime"));
    CHECK(rep.reasons[0].detail.find("failed") != std::string::npos);
    CHECK(rep.strategy_used == "RunFailedLastTime");
}

void test_m3_analyze_changes_detects_metadata_diffs() {
    TEST("M3: analyze_changes detects code/data differences from summaries only");
    ChangeSet a = analyze_changes("sigX", "sigY", "dataA", "dataA", {"u.c"});
    CHECK(a.code_changed);
    CHECK(!a.data_changed);
    CHECK(a.changed_units.size() == 1u);
    ChangeSet b = analyze_changes("sigX", "sigX", "dataA", "dataB", {});
    CHECK(!b.code_changed);
    CHECK(b.data_changed);
}

void test_m3_selection_is_deterministic() {
    TEST("M3: selection is deterministic - identical inputs yield identical output");
    DependencyGraph g = make_graph();
    cdi::history::HistoryStore h = make_history();
    ChangeSet cs; cs.changed_units = {"b.c"};
    auto s1 = create_selection(g, cs, h, Strategy::RunImpacted);
    auto s2 = create_selection(g, cs, h, Strategy::RunImpacted);
    CHECK(s1.selection.selected == s2.selection.selected);
    CHECK(s1.selection.skipped == s2.selection.skipped);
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

void test_m3_integration_selection_feeds_run_selection() {
    TEST("M3 [integration]: a CBT selection drives BuildSession::run_selection; history reduces the set");
    if (!cdi::testmodel::HostMsvcBackend().available()) {
        std::printf("  [host cl.exe unavailable; SKIP]\n"); CHECK(true); return;
    }
    std::error_code ec;
    const std::string work = (std::filesystem::temp_directory_path(ec) / "cdi_m3_work").string();
    Fixture fx; fx.build(); REQUIRE(fx.ok);
    cdi::product::TestEnvironment env; env.name = "m3";
    env.units.push_back(cdi::product::Unit{fx.project.source_unit, "UUT"});

    auto opened = cdi::api::BuildSession::open("host-msvc", work);
    REQUIRE(opened.has_value());
    cdi::api::BuildSession& s = opened.value();
    cdi::api::TestSuite suite = cdi::api::make_test_suite({ fx.project });

    cdi::api::SessionReport all = s.run(env, suite);   // populate history
    REQUIRE(all.built); REQUIRE(!all.results.empty());

    // Build a graph from the executed identities.
    DependencyGraph::Builder gb;
    for (const auto& r : all.results) gb.add_identity(TestKey{r.source_unit, r.function, r.name});
    DependencyGraph g = gb.build();

    // After everything ran, RunNeverExecuted selects nothing (history-driven reduction).
    auto never = create_selection(g, ChangeSet{}, s.history(), Strategy::RunNeverExecuted);
    CHECK(never.selection.selected.empty());

    // RunAll selects everything; feed it into run_selection and confirm it executes.
    auto sel = create_selection(g, ChangeSet{}, s.history(), Strategy::RunAll);
    REQUIRE(sel.selection.selected.size() == all.results.size());
    std::vector<cdi::api::TestId> ids;
    for (const TestKey& k : sel.selection.selected) ids.push_back({k.source_unit, k.function, k.name});
    cdi::api::SessionReport rerun = s.run_selection(env, suite, ids);
    CHECK(rerun.results.size() == ids.size());
}

}  // namespace

void run_m3_cbt_tests() {
    test_m3_graph_impact_and_membership();
    test_m3_strategy_run_all_and_changed();
    test_m3_strategy_impacted();
    test_m3_strategy_failed_and_never();
    test_m3_strategy_identity_function_custom();
    test_m3_strategies_compose();
    test_m3_policies();
    test_m3_explain_has_reasons();
    test_m3_analyze_changes_detects_metadata_diffs();
    test_m3_selection_is_deterministic();
    test_m3_integration_selection_feeds_run_selection();
}
