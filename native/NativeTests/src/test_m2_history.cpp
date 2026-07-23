//==============================================================================
// Stage 3 M2 - TEST RUN HISTORY. HistoryStore is Core-only, Product-safe, DERIVED metadata: append-only,
// deterministic + versioned JSON, atomic writes, graceful corruption recovery. Unit tests need no
// toolchain (hand-built records); an integration test proves a BuildSession auto-appends + persists
// history across runs. History never influences execution.
//==============================================================================

#include "buildapi/build_session.h"
#include "buildapi/test_suite_builder.h"

#include "history/history_store.h"

#include "core/cancellation.h"

// Engine pipeline for a real TestProject fixture (integration only).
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
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace cdi::history;

std::string tmp_path(const std::string& leaf) {
    std::error_code ec;
    return (std::filesystem::temp_directory_path(ec) / ("cdi_m2_" + leaf + ".json")).string();
}

RunRecord mk_run(const std::string& id, const std::string& unit, const std::string& name,
                 const std::string& status, bool passed, long long dur) {
    RunRecord r; r.run_id = id; r.source_unit = unit; r.function = "f"; r.name = name;
    r.status = status; r.passed = passed; r.duration_ms = dur; r.timestamp = id;
    return r;
}
SessionRecord mk_session(const std::string& id, const std::string& env, const std::string& overall,
                         long long dur, std::vector<RunRecord> runs) {
    SessionRecord s; s.session_id = id; s.timestamp = id; s.toolchain = "host-msvc"; s.environment = env;
    s.build_signature = "deadbeef"; s.duration_ms = dur; s.built = (overall != "build-failed");
    s.cancelled = (overall == "cancelled"); s.overall_result = overall;
    s.build_status = s.built ? "built" : "compile"; s.runs = std::move(runs);
    return s;
}

// ---------------------------- unit: model + persistence ---------------------

void test_m2_append_and_query() {
    TEST("M2: append is the only growth; latest/environment queries are read-only");
    HistoryStore h;
    h.append(mk_session("s1", "envA", "passed", 10, {}));
    h.append(mk_session("s2", "envB", "failed", 20, {}));
    h.append(mk_session("s3", "envA", "passed", 30, {}));
    CHECK(h.size() == 3u);
    REQUIRE(h.latest_session() != nullptr);
    CHECK(h.latest_session()->session_id == "s3");
    CHECK(h.sessions_for_environment("envA").size() == 2u);
    CHECK(h.sessions_for_environment("envB").size() == 1u);
}

void test_m2_save_load_roundtrip() {
    TEST("M2: save/load round-trips the store exactly (deterministic JSON)");
    HistoryStore h;
    h.append(mk_session("s1", "env", "passed", 5, { mk_run("s1", "u.c", "t0", "ok", true, 5) }));
    h.append(mk_session("s2", "env", "failed", 7, { mk_run("s2", "u.c", "t0", "ok", false, 7) }));
    const std::string path = tmp_path("roundtrip");
    REQUIRE(h.save(path) == cdi::core::Status::Ok);

    HistoryStore loaded = HistoryStore::load(path);
    REQUIRE(loaded.size() == 2u);
    CHECK(loaded.sessions() == h.sessions());   // value-equal round-trip
}

void test_m2_schema_version_is_explicit() {
    TEST("M2: the persisted document carries an explicit schema version");
    HistoryStore h; h.append(mk_session("s1", "env", "passed", 1, {}));
    const std::string path = tmp_path("schema");
    REQUIRE(h.save(path) == cdi::core::Status::Ok);
    std::ifstream f(path, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    CHECK(text.find("\"schema_version\"") != std::string::npos);
    CHECK(text.find(std::to_string(kSchemaVersion)) != std::string::npos);
}

void test_m2_corruption_recovers_gracefully() {
    TEST("M2: a corrupt history file loads as EMPTY (graceful recovery), never a crash");
    const std::string path = tmp_path("corrupt");
    { std::ofstream f(path, std::ios::binary); f << "{ this is : not valid json ]["; }
    bool recovered = false;
    HistoryStore h = HistoryStore::load(path, &recovered);
    CHECK(recovered);
    CHECK(h.empty());
}

void test_m2_missing_file_is_empty_not_recovery() {
    TEST("M2: a missing history file loads empty and is NOT flagged as a recovery");
    bool recovered = true;
    HistoryStore h = HistoryStore::load(tmp_path("does_not_exist_xyz"), &recovered);
    CHECK(!recovered);
    CHECK(h.empty());
}

void test_m2_statistics_are_derived() {
    TEST("M2: statistics are derived over sessions (total/success/fail/cancel, avg/best/worst)");
    HistoryStore h;
    h.append(mk_session("s1", "e", "passed", 10, {}));
    h.append(mk_session("s2", "e", "built",  30, {}));   // build-only success
    h.append(mk_session("s3", "e", "failed", 20, {}));
    h.append(mk_session("s4", "e", "cancelled", 40, {}));
    Statistics st = h.statistics();
    CHECK(st.total_runs == 4u);
    CHECK(st.successful_runs == 2u);   // passed + built
    CHECK(st.failed_runs == 1u);
    CHECK(st.cancelled_runs == 1u);
    CHECK(st.best_duration_ms == 10);
    CHECK(st.worst_duration_ms == 40);
    CHECK(st.avg_duration_ms == 25);   // (10+30+20+40)/4
    CHECK(st.last_run == "s4");
}

void test_m2_query_by_identity() {
    TEST("M2: per-identity queries - history, latest/previous, and pass/fail aggregation");
    HistoryStore h;
    h.append(mk_session("s1", "e", "passed", 5, { mk_run("s1", "u.c", "t0", "ok", true,  5) }));
    h.append(mk_session("s2", "e", "failed", 6, { mk_run("s2", "u.c", "t0", "ok", false, 6) }));
    h.append(mk_session("s3", "e", "passed", 7, { mk_run("s3", "u.c", "t0", "ok", true,  7) }));

    CHECK(h.history_for("u.c", "f", "t0").size() == 3u);
    REQUIRE(h.latest_execution("u.c", "f", "t0").has_value());
    CHECK(h.latest_execution("u.c", "f", "t0")->run_id == "s3");
    REQUIRE(h.previous_execution("u.c", "f", "t0").has_value());
    CHECK(h.previous_execution("u.c", "f", "t0")->run_id == "s2");

    TestRecord tr = h.test_record("u.c", "f", "t0");
    CHECK(tr.pass_count == 2u);
    CHECK(tr.fail_count == 1u);
    CHECK(tr.last_status == "ok");
}

void test_m2_prune_keeps_last_n() {
    TEST("M2: prune keeps only the most recent N sessions");
    HistoryStore h;
    for (int i = 1; i <= 5; ++i) h.append(mk_session("s" + std::to_string(i), "e", "passed", i, {}));
    h.prune(2);
    REQUIRE(h.size() == 2u);
    CHECK(h.sessions().front().session_id == "s4");
    CHECK(h.sessions().back().session_id == "s5");
}

// ---------------------------- integration: session records history ----------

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

void test_m2_session_records_and_persists() {
    TEST("M2 [integration]: a BuildSession auto-appends history, persists it, and reloads across sessions");
    if (!cdi::testmodel::HostMsvcBackend().available()) {
        std::printf("  [host cl.exe unavailable; SKIP]\n"); CHECK(true); return;
    }
    std::error_code ec;
    const std::string hist = tmp_path("session");
    std::filesystem::remove(hist, ec);   // start clean
    const std::string work = (std::filesystem::temp_directory_path(ec) / "cdi_m2_work").string();

    Fixture fx; fx.build(); REQUIRE(fx.ok);
    cdi::product::TestEnvironment env;
    env.name = "m2-env";
    env.units.push_back(cdi::product::Unit{fx.project.source_unit, "UUT"});

    {
        auto opened = cdi::api::BuildSession::open("host-msvc", work, hist);
        REQUIRE(opened.has_value());
        cdi::api::BuildSession& s = opened.value();
        cdi::api::TestSuite suite = cdi::api::make_test_suite({ fx.project });

        cdi::api::SessionReport r1 = s.run(env, suite);       // build + run (miss)
        REQUIRE(r1.built);
        cdi::api::SessionReport r2 = s.run(env, suite);       // cache hit -> build_reused
        REQUIRE(r2.built);

        REQUIRE(s.history().size() == 2u);
        CHECK(s.history().sessions()[0].build_reused == false);
        CHECK(s.history().sessions()[1].build_reused == true);
        CHECK(s.history().sessions().back().overall_result != "");
        CHECK(!s.history().sessions().back().runs.empty());

        // Cooperative cancellation is recorded explicitly.
        cdi::core::CancellationSource src; src.cancel();
        cdi::api::SessionReport rc = s.run(env, suite, src.token());
        CHECK(rc.cancelled);
        REQUIRE(s.history().size() == 3u);
        CHECK(s.history().sessions().back().overall_result == "cancelled");
    }

    // A NEW session with the same path loads the persisted history (3 sessions), proving durability.
    auto reopened = cdi::api::BuildSession::open("host-msvc", work, hist);
    REQUIRE(reopened.has_value());
    CHECK(reopened.value().history().size() == 3u);
}

}  // namespace

void run_m2_history_tests() {
    test_m2_append_and_query();
    test_m2_save_load_roundtrip();
    test_m2_schema_version_is_explicit();
    test_m2_corruption_recovers_gracefully();
    test_m2_missing_file_is_empty_not_recovery();
    test_m2_statistics_are_derived();
    test_m2_query_by_identity();
    test_m2_prune_keeps_last_n();
    test_m2_session_records_and_persists();
}
