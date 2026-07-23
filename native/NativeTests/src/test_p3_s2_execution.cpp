//==============================================================================
// P3 Stage 2 - EXECUTION WAVE (S2.4 Build Cache + S2.5 Identity Dispatch).
// Cache: identical BuildSignature -> compiler NEVER re-invoked; DataFingerprint is not a cache input.
// Dispatch: run one/subset/all by TestIdentity through the DispatchMap ONLY; execution never rebuilds.
// Integration proves ONE compile, MANY executions. No facade, no cache eviction/persistence (S2.6+).
//==============================================================================

#include "buildorchestrator/build_cache.h"
#include "buildorchestrator/data_fingerprint.h"
#include "buildorchestrator/dispatch.h"
#include "buildorchestrator/harness_build.h"
#include "buildorchestrator/header_bundle_producer.h"
#include "buildorchestrator/msvc_compiler.h"

// Engine pipeline (real TestProject fixture, mirroring the M17 / S2.3 path).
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

// ---- fixtures ---------------------------------------------------------------

BuildSignature sig(std::uint64_t code) {
    BuildSignature s; s.code_hash = code; s.toolchain_id = "x"; s.generator_version = "g"; return s;
}

// A hand-built, BUILD-ONLY artifact (host_executes=false) with three known identities. Lets the cache and
// dispatch LOGIC be tested with no toolchain (run_one_index short-circuits to Unavailable).
BuildArtifact fake(std::uint64_t code) {
    BuildArtifact a;
    a.signature = sig(code);
    a.exe_path = "fake.exe";
    a.work_dir = "w";
    a.host_executes = false;
    a.dispatch_map.ordered = { {"u", "f", "t0"}, {"u", "f", "t1"}, {"u", "f", "t2"} };
    return a;
}

const char* kClassify =
    "int classify(int speed){\n"
    "    if (speed > 100) return 2;\n"
    "    if (speed < 0) return 0;\n"
    "    return 1;\n"
    "}\n";

struct Fixture {
    std::unique_ptr<cdi::core::Arena> arena = std::make_unique<cdi::core::Arena>();
    cdi::frontend::SourceManager sm;
    cdi::core::DiagnosticSink d;
    cdi::semantic::SemanticModel sema;
    cdi::analysis::ProgramModel prog;
    cdi::profile::TASKINGProfile profile;
    TestProject project;
    bool ok = false;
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
    return (std::filesystem::temp_directory_path(ec) / ("cdi_s25_" + leaf)).string();
}

// ============================ S2.4 Cache ====================================

void test_cache_miss_then_hit_no_recompile() {
    TEST("S2.4: miss compiles once; an identical BuildSignature HITS and never recompiles");
    BuildCache c; int compiles = 0;
    auto thunk = [&]() -> BuildOutcome { ++compiles; return fake(1); };

    auto r1 = c.get_or_build(sig(1), thunk);
    REQUIRE(r1.has_value());
    CHECK(compiles == 1);
    CHECK(c.size() == 1u);

    auto r2 = c.get_or_build(sig(1), thunk);
    REQUIRE(r2.has_value());
    CHECK(compiles == 1);                                  // HIT: compiler NOT invoked again
    CHECK(&r1.value().get() == &r2.value().get());         // same immutable artifact reused (not duplicated)
}

void test_cache_different_signature_recompiles() {
    TEST("S2.4: a different BuildSignature forces a fresh build");
    BuildCache c; int compiles = 0;
    (void)c.get_or_build(sig(1), [&]() -> BuildOutcome { ++compiles; return fake(1); });
    (void)c.get_or_build(sig(2), [&]() -> BuildOutcome { ++compiles; return fake(2); });
    CHECK(compiles == 2);
    CHECK(c.size() == 2u);
}

void test_cache_failure_not_stored() {
    TEST("S2.4: a build FAILURE is not cached (a fixed environment can retry)");
    BuildCache c;
    auto r = c.get_or_build(sig(9), []() -> BuildOutcome {
        return BuildFailure{BuildFailure::Stage::Compile, "boom", "log"};
    });
    CHECK(!r.has_value());
    CHECK(r.error().stage == BuildFailure::Stage::Compile);
    CHECK(!c.contains(sig(9)));
    CHECK(c.size() == 0u);
}

void test_cache_handle_lifetime() {
    TEST("S2.4: BuildArtifactHandle shares ownership - copies stay valid, alias the same artifact");
    BuildCache c;
    auto r = c.get_or_build(sig(5), [&]() -> BuildOutcome { return fake(5); });
    REQUIRE(r.has_value());
    BuildArtifactHandle h = r.value();
    BuildArtifactHandle h2 = h;
    CHECK(h.valid() && h2.valid());
    CHECK(&h.get() == &h2.get());
    CHECK(h.get().exe_path == "fake.exe");
}

// ============================ Mandatory architectural assertions ============

void test_cache_datafingerprint_does_not_invalidate() {
    TEST("S2.4 [mandatory]: the cache keys on BuildSignature ONLY - DataFingerprint is not an input");
    BuildCache c; int compiles = 0;
    DataFingerprint d1{ { {"u.c", 1} } };
    DataFingerprint d2{ { {"u.c", 2} } };          // test data "changed"
    CHECK(!(d1 == d2));                             // the data really differs...
    (void)c.get_or_build(sig(7), [&]() -> BuildOutcome { ++compiles; return fake(7); });
    (void)c.get_or_build(sig(7), [&]() -> BuildOutcome { ++compiles; return fake(7); });
    CHECK(compiles == 1);                           // ...yet the same BuildSignature still HITS
}

void test_cache_signature_change_forces_rebuild() {
    TEST("S2.4 [mandatory]: a BuildSignature change (code axis) forces a rebuild");
    BuildCache c; int compiles = 0;
    (void)c.get_or_build(sig(1), [&]() -> BuildOutcome { ++compiles; return fake(1); });
    (void)c.get_or_build(sig(1), [&]() -> BuildOutcome { ++compiles; return fake(1); });  // hit
    (void)c.get_or_build(sig(2), [&]() -> BuildOutcome { ++compiles; return fake(2); });  // miss
    CHECK(compiles == 2);
}

void test_reuse_same_executable_across_runs() {
    TEST("S2.4/S2.5 [mandatory]: running TC0->TC1->TC2 reuses one artifact; execution never rebuilds");
    BuildCache c; int compiles = 0;
    auto r = c.get_or_build(sig(3), [&]() -> BuildOutcome { ++compiles; return fake(3); });
    REQUIRE(r.has_value());
    const BuildArtifact& art = r.value().get();
    (void)run_selection(art, Selection::one(TestIdentity{"u", "f", "t0"}), BackendConfig{});
    (void)run_selection(art, Selection::one(TestIdentity{"u", "f", "t1"}), BackendConfig{});
    (void)run_selection(art, Selection::one(TestIdentity{"u", "f", "t2"}), BackendConfig{});
    CHECK(compiles == 1);                           // execution touched neither compiler nor cache
}

// ============================ S2.5 Dispatch =================================

void test_dispatch_run_all() {
    TEST("S2.5: run-all resolves every case in dispatch order");
    auto out = run_selection(fake(1), Selection::all(), BackendConfig{});
    REQUIRE(out.size() == 3u);
    CHECK(out[0].identity.name == "t0");
    CHECK(out[2].identity.name == "t2");
    for (const auto& o : out) CHECK(o.status == ExecStatus::Unavailable);   // build-only artifact
}

void test_dispatch_run_one_and_subset() {
    TEST("S2.5: run-one and run-subset select exactly the requested identities");
    auto one = run_selection(fake(1), Selection::one(TestIdentity{"u", "f", "t1"}), BackendConfig{});
    REQUIRE(one.size() == 1u);
    CHECK(one[0].identity.name == "t1");

    auto sub = run_selection(fake(1),
        Selection::subset({ {"u", "f", "t0"}, {"u", "f", "t2"} }), BackendConfig{});
    REQUIRE(sub.size() == 2u);
    CHECK(sub[0].identity.name == "t0");
    CHECK(sub[1].identity.name == "t2");
}

void test_dispatch_unknown_identity_isolated() {
    TEST("S2.5: an unknown TestIdentity is isolated (InvalidConfiguration); others still run");
    auto out = run_selection(fake(1),
        Selection::subset({ {"u", "f", "ghost"}, {"u", "f", "t0"} }), BackendConfig{});
    REQUIRE(out.size() == 2u);
    CHECK(out[0].identity.name == "ghost");
    CHECK(out[0].status == ExecStatus::InvalidConfiguration);
    CHECK(out[1].status == ExecStatus::Unavailable);   // known -> reached execution (build-only here)
}

void test_dispatch_duplicate_identity_collapsed() {
    TEST("S2.5: duplicate identities in a subset are collapsed (each test runs once)");
    auto out = run_selection(fake(1),
        Selection::subset({ {"u", "f", "t0"}, {"u", "f", "t0"}, {"u", "f", "t1"} }), BackendConfig{});
    CHECK(out.size() == 2u);
}

void test_dispatch_only_via_dispatch_map() {
    TEST("S2.5: an identity absent from the DispatchMap cannot execute (DispatchMap is the only translator)");
    auto out = run_selection(fake(1), Selection::one(TestIdentity{"other.c", "g", "x"}), BackendConfig{});
    REQUIRE(out.size() == 1u);
    CHECK(out[0].status == ExecStatus::InvalidConfiguration);
}

// ============================ INTEGRATION: build once, run many =============

void test_execution_integration_one_compile_many_runs() {
    TEST("S2.4/S2.5 [integration]: ONE compile, MANY executions (run one/all), no recompilation");
    if (!cdi::testmodel::HostMsvcBackend().available()) {
        std::printf("  [host cl.exe unavailable; SKIP]\n"); CHECK(true); return;
    }
    Fixture fx; fx.build(); REQUIRE(fx.ok);
    HeaderBundle hb = make_header_bundle(fx.profile, false);
    RenderRequest rr; rr.project = &fx.project; rr.coverage_enabled = false;
    MsvcHarnessCompiler msvc; BackendConfig cfg;
    const BuildSignature s = sig(100);

    BuildCache cache; int compiles = 0;
    auto thunk = [&]() -> BuildOutcome {
        ++compiles;
        return build_harness(rr, hb, msvc, cfg, s, work_under("exec"));
    };

    auto h = cache.get_or_build(s, thunk);
    if (!h.has_value()) std::printf("  build failed [%s]: %s\n", h.error().stage_name(), h.error().log.c_str());
    REQUIRE(h.has_value());
    CHECK(compiles == 1);
    const BuildArtifact& art = h.value().get();
    REQUIRE(art.dispatch_map.size() >= 1u);

    // Run ONE by identity.
    const TestIdentity first = art.dispatch_map.at(0);
    auto one = run_selection(art, Selection::one(first), cfg);
    REQUIRE(one.size() == 1u);
    CHECK(one[0].status == ExecStatus::Ok);           // the built exe actually ran

    // Run ALL - each case executes; still no recompilation.
    auto all = run_selection(art, Selection::all(), cfg);
    CHECK(all.size() == art.dispatch_map.size());
    bool any_ok = false;
    for (const auto& o : all) if (o.status == ExecStatus::Ok) any_ok = true;
    CHECK(any_ok);

    // A second get_or_build for the same signature is a HIT: ONE compile total, many executions.
    auto h2 = cache.get_or_build(s, thunk);
    REQUIRE(h2.has_value());
    CHECK(compiles == 1);
    CHECK(&h2.value().get() == &art);                 // same executable reused

    // RunReport aggregation (execution only; build succeeded, so it is "built").
    RunReport rep = execute_selection(art, Selection::all(), cfg);
    CHECK(rep.built());
    CHECK(rep.signature.code_hash == 100u);
    CHECK(rep.outcomes.size() == all.size());
}

}  // namespace

void run_p3_s2_execution_tests() {
    // S2.4 cache
    test_cache_miss_then_hit_no_recompile();
    test_cache_different_signature_recompiles();
    test_cache_failure_not_stored();
    test_cache_handle_lifetime();
    // Mandatory architectural assertions
    test_cache_datafingerprint_does_not_invalidate();
    test_cache_signature_change_forces_rebuild();
    test_reuse_same_executable_across_runs();
    // S2.5 dispatch
    test_dispatch_run_all();
    test_dispatch_run_one_and_subset();
    test_dispatch_unknown_identity_isolated();
    test_dispatch_duplicate_identity_collapsed();
    test_dispatch_only_via_dispatch_map();
    // Integration
    test_execution_integration_one_compile_many_runs();
}
