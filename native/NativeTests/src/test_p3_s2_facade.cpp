//==============================================================================
// P3 Stage 2 - S2.6 BUILD/RUN FACADE. Environment-level orchestration + multi-UUT aggregation over the
// frozen S2.1-S2.5 primitives. Thin: no new cache/execution/signature behaviour. BuildError short-circuits.
// Fake compilers exercise the orchestration without a toolchain; one integration proves the real facade.
//==============================================================================

#include "buildorchestrator/build_facade.h"
#include "buildorchestrator/msvc_compiler.h"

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

using namespace cdi::build;
using cdi::testmodel::ExecStatus;
using cdi::testmodel::TestProject;
using cdi::testmodel::TestCase;
using cdi::execution::BackendConfig;

// A compiler that always fails (no toolchain needed) - to drive the BuildError short-circuit.
struct FailCompiler final : IHarnessCompiler {
    [[nodiscard]] std::string id() const override { return "fail"; }
    [[nodiscard]] cdi::core::Result<CompiledExe>
    compile(const std::string&, const cdi::execution::BackendConfig&, std::string_view) override {
        return cdi::core::Status::IoError;
    }
};

BuildArtifactHandle mk_art(const std::string& src, const std::vector<std::string>& names) {
    BuildArtifact a;
    a.exe_path = "x"; a.work_dir = "w"; a.host_executes = false; a.signature.code_hash = 1;
    for (const std::string& n : names) a.dispatch_map.ordered.push_back(TestIdentity{src, "f", n});
    return BuildArtifactHandle{std::make_shared<const BuildArtifact>(std::move(a))};
}

TestProject mkproj(const std::string& src) {
    TestProject p; p.source_unit = src;
    TestCase tc; tc.cut = "f"; tc.name = "t0"; p.cases.push_back(tc);
    return p;
}

std::string work_under(const std::string& leaf) {
    std::error_code ec;
    return (std::filesystem::temp_directory_path(ec) / ("cdi_s26_" + leaf)).string();
}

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

// ============================ Multi-UUT aggregation / routing ================

void test_facade_run_all_aggregates_across_uuts() {
    TEST("S2.6: run-all aggregates every test of every UUT artifact");
    std::vector<BuildArtifactHandle> arts = { mk_art("a.c", {"t0", "t1"}), mk_art("b.c", {"t2"}) };
    auto out = run_environment_artifacts(arts, Selection::all(), BackendConfig{});
    REQUIRE(out.size() == 3u);                             // 2 from a.c + 1 from b.c
    CHECK(out[0].identity.source_unit == "a.c");
    CHECK(out[2].identity.source_unit == "b.c");
}

void test_facade_subset_routes_to_owning_uut() {
    TEST("S2.6: a subset routes each identity to the UUT artifact that owns it");
    std::vector<BuildArtifactHandle> arts = { mk_art("a.c", {"t0", "t1"}), mk_art("b.c", {"t2", "t3"}) };
    auto out = run_environment_artifacts(arts,
        Selection::subset({ {"a.c", "f", "t1"}, {"b.c", "f", "t2"} }), BackendConfig{});
    REQUIRE(out.size() == 2u);
    CHECK(out[0].identity.name == "t1");
    CHECK(out[1].identity.name == "t2");
}

void test_facade_unknown_identity_isolated() {
    TEST("S2.6: an identity in no built UUT is isolated as InvalidConfiguration");
    std::vector<BuildArtifactHandle> arts = { mk_art("a.c", {"t0"}) };
    auto out = run_environment_artifacts(arts,
        Selection::subset({ {"z.c", "f", "ghost"}, {"a.c", "f", "t0"} }), BackendConfig{});
    REQUIRE(out.size() == 2u);
    CHECK(out[0].status == ExecStatus::InvalidConfiguration);
    CHECK(out[1].status == ExecStatus::Unavailable);       // owned, reached execution (build-only here)
}

void test_facade_subset_dedup_across_env() {
    TEST("S2.6: duplicate identities are collapsed across the environment");
    std::vector<BuildArtifactHandle> arts = { mk_art("a.c", {"t0", "t1"}) };
    auto out = run_environment_artifacts(arts,
        Selection::subset({ {"a.c", "f", "t0"}, {"a.c", "f", "t0"} }), BackendConfig{});
    CHECK(out.size() == 1u);
}

// ============================ Build short-circuit ===========================

void test_facade_association_ambiguous_short_circuits() {
    TEST("S2.6: an ambiguous association is a Config BuildError before any compile");
    cdi::product::TestEnvironment env;
    env.units.push_back(cdi::product::Unit{"u.c", "UUT"});
    std::vector<TestProject> projs = { mkproj("u.c"), mkproj("u.c") };   // duplicate source_unit
    FailCompiler fc; BuildCache cache; cdi::profile::TASKINGProfile profile;
    ResolvedToolchain tc; tc.compiler_path = "anything";
    auto r = build_environment(env, projs, profile, tc, fc, cache, work_under("assoc"));
    REQUIRE(r.build_status.has_value());
    CHECK(r.build_status->stage == BuildFailure::Stage::Config);
    CHECK(r.artifacts.empty());
}

void test_facade_build_error_short_circuits() {
    TEST("S2.6: a failing UUT compile short-circuits the wave (no artifacts)");
    Fixture fx; fx.build(); REQUIRE(fx.ok);
    cdi::product::TestEnvironment env;
    env.units.push_back(cdi::product::Unit{fx.project.source_unit, "UUT"});
    std::vector<TestProject> projs = { fx.project };
    FailCompiler fc; BuildCache cache;
    ResolvedToolchain tc; tc.compiler_path = "anything";
    auto r = build_environment(env, projs, fx.profile, tc, fc, cache, work_under("fail"));
    REQUIRE(r.build_status.has_value());
    CHECK(r.build_status->stage == BuildFailure::Stage::Compile);   // render ok, compile failed
    CHECK(r.artifacts.empty());
}

void test_facade_run_build_error_yields_no_outcomes() {
    TEST("S2.6: run_environment with an unavailable toolchain reports the BuildError and no outcomes");
    Fixture fx; fx.build(); REQUIRE(fx.ok);
    cdi::product::TestEnvironment env;
    env.units.push_back(cdi::product::Unit{fx.project.source_unit, "UUT"});
    std::vector<TestProject> projs = { fx.project };
    MsvcHarnessCompiler msvc; BuildCache cache;
    ResolvedToolchain bad; bad.vcvars_path = "C:/definitely/not/here/vcvars.bat";
    RunReport rep = run_environment(env, projs, fx.profile, bad, msvc, cache, work_under("badtc"));
    CHECK(!rep.built());
    REQUIRE(rep.build_status.has_value());
    CHECK(rep.build_status->stage == BuildFailure::Stage::Config);
    CHECK(rep.outcomes.empty());
}

// ============================ INTEGRATION: real facade ======================

void test_facade_integration_end_to_end() {
    TEST("S2.6 [integration]: run_environment builds (once, cached) and runs a real environment");
    if (!cdi::testmodel::HostMsvcBackend().available()) {
        std::printf("  [host cl.exe unavailable; SKIP]\n"); CHECK(true); return;
    }
    Fixture fx; fx.build(); REQUIRE(fx.ok);
    cdi::product::TestEnvironment env;
    env.units.push_back(cdi::product::Unit{fx.project.source_unit, "UUT"});
    std::vector<TestProject> projs = { fx.project };
    MsvcHarnessCompiler msvc; BuildCache cache;
    ResolvedToolchain tc; tc.profile = "host-msvc"; tc.compiler_path = "cl.exe"; tc.host_executes = true;

    RunReport rep = run_environment(env, projs, fx.profile, tc, msvc, cache, work_under("facade"), Selection::all());
    if (!rep.built()) std::printf("  build failed [%s]: %s\n", rep.build_status->stage_name(), rep.build_status->log.c_str());
    REQUIRE(rep.built());
    REQUIRE(!rep.outcomes.empty());
    bool any_ok = false; for (const auto& o : rep.outcomes) if (o.status == ExecStatus::Ok) any_ok = true;
    CHECK(any_ok);
    CHECK(cache.size() == 1u);                              // one UUT artifact cached

    // A second run reuses the cache (no new entry): build once, run many.
    RunReport rep2 = run_environment(env, projs, fx.profile, tc, msvc, cache, work_under("facade"), Selection::all());
    CHECK(rep2.built());
    CHECK(cache.size() == 1u);                              // still one entry -> reused, not rebuilt
}

}  // namespace

void run_p3_s2_facade_tests() {
    test_facade_run_all_aggregates_across_uuts();
    test_facade_subset_routes_to_owning_uut();
    test_facade_unknown_identity_isolated();
    test_facade_subset_dedup_across_env();
    test_facade_association_ambiguous_short_circuits();
    test_facade_build_error_short_circuits();
    test_facade_run_build_error_yields_no_outcomes();
    test_facade_integration_end_to_end();
}
