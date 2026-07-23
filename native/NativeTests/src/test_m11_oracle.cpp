//==============================================================================
// M11 Oracle & Verification Engine - golden (record/replay), user (correctness) oracle,
// verification, regression detection, and execution history. Runs on the host backend.
//==============================================================================

#include "analysis/program_analyzer.h"
#include "core/arena.h"
#include "core/diagnostic.h"
#include "frontend/parser.h"
#include "frontend/preprocessor.h"
#include "frontend/source_manager.h"
#include "generation/harness_generator.h"
#include "profile/tasking_profile.h"
#include "semantic/analyzer.h"
#include "strategy/strategy_engine.h"
#include "testmodel/builder.h"
#include "testmodel/host_backend.h"
#include "testmodel/oracle_engine.h"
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
using namespace cdi::testmodel;
using cdi::profile::TASKINGProfile;

namespace {

const char* kClassifyV1 =
    "extern int g_out;\n"
    "int svc_read(int id);\n"
    "int classify(int speed, int mode){\n"
    "    g_out = mode;\n"
    "    if (speed > 100) return svc_read(mode) + 1;\n"
    "    if (speed < 0) return -1;\n"
    "    return 0;\n"
    "}\n";

struct Env {
    SourceManager sm; DiagnosticSink d;
    std::unique_ptr<Arena> arena = std::make_unique<Arena>();
    SemanticModel sema; ProgramModel prog;
    TASKINGProfile profile;
    std::string compat, runtime;
    TestProject proj;
    bool ok = false;

    void build(std::string_view src, std::string_view cut) {
        FileId f = sm.add_virtual_file("cut.c", std::string(src));
        Preprocessor pp(sm, &profile, d); pp.seed_predefined(); (void)pp.set_main_file(f);
        std::vector<Token> toks = pp.run();
        Parser parser(toks, &profile, *arena, d);
        Decl* tu = parser.parse_translation_unit();
        Analyzer az(&profile, d); az.analyze(tu, sema);
        ProgramAnalyzer pa(sema); pa.analyze(tu, prog);
        FunctionInfo* fi = nullptr;
        for (auto& x : prog.functions) if (x.sym && x.sym->name == cut) fi = &x;
        if (!fi) return;
        StrategyEngine eng(sema, prog); StrategyStats st{};
        TestPlan plan = eng.analyze(*fi, st);
        TestProjectBuilder b(sema, prog, &profile);
        proj = b.build(*fi, plan, src);
        cdi::generation::HarnessGenerator hg(sema, prog, &profile);
        compat = hg.generate_compat_header();
        runtime = hg.generate_runtime_header();
        ok = true;
    }
};

void test_golden_record_and_replay() {
    TEST("M11: record a golden baseline, then verify replays it green");
    HostMsvcBackend backend;
    if (!backend.available()) { std::printf("  [host backend unavailable; SKIP]\n"); CHECK(true); return; }
    Env e; e.build(kClassifyV1, "classify"); REQUIRE(e.ok);

    OracleEngine oracle(backend, e.compat, e.runtime);
    REQUIRE(oracle.record_golden(e.proj));

    // Golden populated expected values on at least one case (kind = Golden = regression oracle).
    bool any_golden = false;
    for (auto& c : e.proj.cases)
        if (c.oracle.kind == OracleSpec::Kind::Golden &&
            (c.oracle.has_expected_return || !c.oracle.expected_globals.empty())) any_golden = true;
    CHECK(any_golden);

    VerificationReport rep = oracle.verify(e.proj, "baseline");
    CHECK(rep.ran);
    CHECK(rep.total > 0);
    CHECK(rep.failed == 0);        // replay of a just-recorded baseline is deterministic-green
    CHECK(rep.regressions == 0);
    std::printf("  golden replay: %d/%d passed, %d regressions\n", rep.passed, rep.total, rep.regressions);

    // Execution history was written into the cases.
    bool any_history = false;
    for (auto& c : e.proj.cases) if (!c.history.empty()) any_history = true;
    CHECK(any_history);
}

void test_regression_detected() {
    TEST("M11: changing CUT behaviour AFTER recording golden is flagged as a regression");
    HostMsvcBackend backend;
    if (!backend.available()) { std::printf("  [host backend unavailable; SKIP]\n"); CHECK(true); return; }
    Env e; e.build(kClassifyV1, "classify"); REQUIRE(e.ok);

    OracleEngine oracle(backend, e.compat, e.runtime);
    REQUIRE(oracle.record_golden(e.proj));
    VerificationReport base = oracle.verify(e.proj, "v1");
    REQUIRE(base.failed == 0);

    // Regress the CUT: the fall-through now returns 7 instead of 0 (same signature).
    const char* v2 =
        "extern int g_out;\n"
        "int svc_read(int id);\n"
        "int classify(int speed, int mode){\n"
        "    g_out = mode;\n"
        "    if (speed > 100) return svc_read(mode) + 1;\n"
        "    if (speed < 0) return -1;\n"
        "    return 7;   /* was 0 */\n"
        "}\n";
    REQUIRE(!e.proj.cuts.empty());
    e.proj.cuts[0].source = v2;

    VerificationReport reg = oracle.verify(e.proj, "v2");
    CHECK(reg.ran);
    CHECK(reg.failed > 0);          // the nominal/return-0 cases now mismatch the golden
    CHECK(reg.regressions > 0);     // and they HAD a baseline -> regressions
    std::printf("  after regression: %d failed, %d regressions\n", reg.failed, reg.regressions);
}

void test_user_correctness_oracle() {
    TEST("M11: a USER oracle with a wrong expected value fails (correctness, not regression)");
    HostMsvcBackend backend;
    if (!backend.available()) { std::printf("  [host backend unavailable; SKIP]\n"); CHECK(true); return; }
    Env e; e.build(kClassifyV1, "classify"); REQUIRE(e.ok);
    REQUIRE(!e.proj.cases.empty());

    OracleEngine oracle(backend, e.compat, e.runtime);
    // No golden. Assert a deliberately WRONG expected return on one case (a correctness oracle).
    OracleEngine::set_user_return(e.proj.cases[0], 999999, /*specification=*/false);
    CHECK(e.proj.cases[0].oracle.kind == OracleSpec::Kind::User);

    VerificationReport rep = oracle.verify(e.proj, "user");
    CHECK(rep.ran);
    CHECK(rep.failed >= 1);         // the wrong user expectation fails
    // It is a regression-count too (it had a user baseline) - the engine tracks kind separately.
    CHECK(e.proj.cases[0].oracle.kind == OracleSpec::Kind::User);
}

void test_history_persists() {
    TEST("M11: execution history survives serialize/deserialize");
    HostMsvcBackend backend;
    if (!backend.available()) { std::printf("  [host backend unavailable; SKIP]\n"); CHECK(true); return; }
    Env e; e.build(kClassifyV1, "classify"); REQUIRE(e.ok);
    OracleEngine oracle(backend, e.compat, e.runtime);
    REQUIRE(oracle.record_golden(e.proj));
    (void)oracle.verify(e.proj, "run1");

    std::string doc = serialize(e.proj);
    TestProject loaded; std::string err;
    REQUIRE(deserialize(doc, loaded, err));
    bool history_preserved = false;
    for (auto& c : loaded.cases)
        if (!c.history.empty() && c.history[0].timestamp == "run1") history_preserved = true;
    CHECK(history_preserved);
}

}  // namespace

void run_m11_oracle_tests() {
    test_golden_record_and_replay();
    test_regression_detected();
    test_user_correctness_oracle();
    test_history_persists();
}
