//==============================================================================
// Stage 3 M1 - PUBLIC BUILD/RUN API. The BuildSession is the Product-facing boundary: it exposes only
// Product/api/Core types and composes the completed Build Orchestrator (Stage 2) behind PIMPL. Unit tests
// need no toolchain; an integration test drives a real session (build/run/run_selection) with progress +
// cooperative cancellation. No engine type crosses the api surface.
//==============================================================================

#include "buildapi/build_session.h"
#include "buildapi/test_suite_builder.h"   // engine-facing: fills a TestSuite from TestProjects

#include "core/cancellation.h"

// Engine pipeline for a real TestProject fixture.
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
using cdi::testmodel::TestProject;

const char* kClassify =
    "int classify(int speed){\n  if (speed > 100) return 2;\n  if (speed < 0) return 0;\n  return 1;\n}\n";

struct Fixture {
    std::unique_ptr<cdi::core::Arena> arena = std::make_unique<cdi::core::Arena>();
    cdi::frontend::SourceManager sm; cdi::core::DiagnosticSink d;
    cdi::semantic::SemanticModel sema; cdi::analysis::ProgramModel prog;
    cdi::profile::TASKINGProfile profile; TestProject project; bool ok = false;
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
    return (std::filesystem::temp_directory_path(ec) / ("cdi_m1_" + leaf)).string();
}

cdi::product::TestEnvironment env_for(const TestProject& p) {
    cdi::product::TestEnvironment env;
    env.name = "m1-env";
    env.units.push_back(cdi::product::Unit{p.source_unit, "UUT"});
    return env;
}

// ---------------------------- unit (no toolchain) ---------------------------

void test_m1_open_unknown_profile_fails() {
    TEST("M1: opening a session for an unknown toolchain profile fails (never invents one)");
    auto s = BuildSession::open("no-such-toolchain", work_under("unknown"));
    CHECK(!s.has_value());
}

void test_m1_testsuite_is_opaque_handle() {
    TEST("M1: TestSuite is an opaque, Product-safe handle over the engine test projects");
    Fixture fx; fx.build(); REQUIRE(fx.ok);
    TestSuite suite = make_test_suite({ fx.project });
    CHECK(!suite.empty());
    CHECK(suite.size() == 1u);
    TestSuite none = make_test_suite({});
    CHECK(none.empty());
}

// ---------------------------- integration (host cl.exe) ---------------------

void test_m1_session_build_run_select_progress_cancel() {
    TEST("M1 [integration]: one session builds once (cached) and runs via the Product-safe API");
    auto opened = BuildSession::open("host-msvc", work_under("session"));
    if (!opened.has_value()) { std::printf("  [host toolchain unavailable; SKIP]\n"); CHECK(true); return; }
    BuildSession& s = opened.value();

    Fixture fx; fx.build(); REQUIRE(fx.ok);
    cdi::product::TestEnvironment env = env_for(fx.project);
    TestSuite suite = make_test_suite({ fx.project });

    // build() only -> built, no results.
    SessionReport b = s.build(env, suite);
    if (!b.built) std::printf("  build failed [%s]: %s\n", b.failure_stage.c_str(), b.failure_message.c_str());
    REQUIRE(b.built);
    CHECK(b.results.empty());

    // run() all, with a progress callback collecting the lifecycle.
    std::vector<ProgressEvent::Phase> phases;
    ProgressCallback cb = [&](const ProgressEvent& e) { phases.push_back(e.phase); };
    SessionReport all = s.run(env, suite, {}, cb);
    REQUIRE(all.built);
    REQUIRE(!all.results.empty());
    bool any_ok = false; for (const auto& r : all.results) if (r.status == "ok") any_ok = true;
    CHECK(any_ok);

    // Progress lifecycle was reported with Product-safe events.
    auto saw = [&](ProgressEvent::Phase p) { for (auto x : phases) if (x == p) return true; return false; };
    CHECK(saw(ProgressEvent::Phase::BuildStarted));
    CHECK(saw(ProgressEvent::Phase::BuildCompleted));
    CHECK(saw(ProgressEvent::Phase::ExecutionStarted));
    CHECK(saw(ProgressEvent::Phase::TestStarted));
    CHECK(saw(ProgressEvent::Phase::TestFinished));
    CHECK(saw(ProgressEvent::Phase::ExecutionCompleted));

    // run_selection on the first real identity -> exactly that test.
    TestId first{ all.results[0].source_unit, all.results[0].function, all.results[0].name };
    SessionReport sel = s.run_selection(env, suite, { first });
    REQUIRE(sel.results.size() == 1u);
    CHECK(sel.results[0].name == first.name);

    // run_selection on an unknown identity -> isolated InvalidConfiguration (Product-safe text).
    SessionReport bad = s.run_selection(env, suite, { TestId{"nope.c", "f", "ghost"} });
    REQUIRE(bad.results.size() == 1u);
    CHECK(bad.results[0].status == "invalid-configuration");

    // Cooperative cancellation: a pre-cancelled token stops execution (build already cached).
    cdi::core::CancellationSource src; src.cancel();
    SessionReport cancelled = s.run(env, suite, src.token());
    CHECK(cancelled.built);          // build was a cache hit, not re-run
    CHECK(cancelled.cancelled);      // execution observed the cancellation
    CHECK(cancelled.results.empty()); // stopped before the first test
}

}  // namespace

void run_m1_public_api_tests() {
    test_m1_open_unknown_profile_fails();
    test_m1_testsuite_is_opaque_handle();
    test_m1_session_build_run_select_progress_cancel();
}
