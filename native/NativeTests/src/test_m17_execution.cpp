//==============================================================================
// M17 Execution Platform - the canonical TestProject runs through interchangeable execution
// backends selected by CAPABILITY, never by compiler-specific if-statements. Host-MSVC executes;
// the GCC backend (tricore-elf-gcc here) BUILDS the identical harness; the TASKING backend is a
// skeleton that returns a structured error and NEVER fakes success or bypasses licensing.
//==============================================================================

#include "analysis/program_analyzer.h"
#include "core/arena.h"
#include "core/diagnostic.h"
#include "coverage/coverage_report.h"
#include "coverage/instrumentor.h"
#include "execution/backend_manager.h"
#include "execution/gcc_backend.h"
#include "execution/tasking_backend.h"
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
using namespace cdi::execution;
using cdi::profile::TASKINGProfile;

namespace {

const char* kClassify =
    "int classify(int speed){\n"
    "    if (speed > 100) return 2;\n"
    "    if (speed < 0) return 0;\n"
    "    return 1;\n"
    "}\n";

// Build the canonical project + a rendered, coverage-instrumented harness for classify.
struct Built {
    std::unique_ptr<Arena> arena = std::make_unique<Arena>();
    SourceManager sm; DiagnosticSink d; SemanticModel sema; ProgramModel prog; TASKINGProfile profile;
    TestProject project;
    std::string harness;
    bool ok = false;
    void build() {
        FileId file = sm.add_virtual_file("cut.c", kClassify);
        Preprocessor pp(sm, &profile, d); pp.seed_predefined(); (void)pp.set_main_file(file);
        std::vector<Token> toks = pp.run();
        Parser parser(toks, &profile, *arena, d);
        Decl* tu = parser.parse_translation_unit();
        Analyzer az(&profile, d); az.analyze(tu, sema);
        ProgramAnalyzer pa(sema); pa.analyze(tu, prog);
        FunctionInfo* cut = nullptr;
        for (auto& f : prog.functions) if (f.sym && f.sym->name == "classify") cut = &f;
        if (!cut) return;
        cdi::strategy::StrategyEngine strat(sema, prog); cdi::strategy::StrategyStats ss{};
        cdi::strategy::TestPlan plan = strat.analyze(*cut, ss);
        TestProjectBuilder builder(sema, prog, &profile);
        project = builder.build(*cut, plan, kClassify);
        cdi::coverage::Instrumentor inst; cdi::coverage::CoveragePlan cplan;
        project.cuts[0].source = inst.instrument(kClassify, cut->decl->body, sm, file, cplan);
        project.coverage_enabled = true;
        cdi::generation::HarnessGenerator hg(sema, prog, &profile);
        std::string compat  = hg.generate_compat_header();
        std::string runtime = hg.generate_runtime_header() + cdi::coverage::generate_coverage_runtime();
        harness = render_suite(project, compat, runtime);
        ok = true;
    }
};

//------------------------------------------------------------------------------
// Discovery + capability model (no host toolchain required to run this test).
//------------------------------------------------------------------------------
void test_discovery_and_capabilities() {
    TEST("M17: manager discovers backends and their capabilities (not compiler if-statements)");
    BackendManager mgr;
    mgr.register_backend(std::make_shared<HostMsvcBackend>());
    mgr.register_backend(std::make_shared<GccBackend>());
    mgr.register_backend(std::make_shared<TaskingBackend>());

    auto found = mgr.discover();
    REQUIRE(found.size() == 3);
    for (const auto& d : found)
        std::printf("  %-12s avail=%d  build=%d exec=%d oracle=%d cov=%d  | %s\n",
                    d.id.c_str(), (int)d.available, (int)d.capabilities.build, (int)d.capabilities.execute,
                    (int)d.capabilities.oracle, (int)d.capabilities.coverage, d.version.c_str());
    // Host advertises the full set; TASKING advertises build+execute but is gated by availability.
    IExecutionBackend* host = mgr.get("host-msvc");
    REQUIRE(host);
    CHECK(host->capabilities().build && host->capabilities().execute &&
          host->capabilities().oracle && host->capabilities().coverage);
    IExecutionBackend* tsk = mgr.get("tasking-ctc");
    REQUIRE(tsk);
    CHECK(tsk->capabilities().build && tsk->capabilities().execute);
}

//------------------------------------------------------------------------------
// Capability-based selection: pick an executing backend without naming it.
//------------------------------------------------------------------------------
void test_capability_selection() {
    TEST("M17: select() finds a backend by required capability, not by id");
    BackendManager mgr;
    auto host = std::make_shared<HostMsvcBackend>();
    mgr.register_backend(host);
    mgr.register_backend(std::make_shared<GccBackend>());
    mgr.register_backend(std::make_shared<TaskingBackend>());

    BackendCapabilities need_exec; need_exec.execute = true; need_exec.coverage = true;
    IExecutionBackend* picked = mgr.select(need_exec);
    if (host->available()) {
        REQUIRE(picked);
        CHECK(picked->id() == "host-msvc");           // only the host both executes and is available
    } else {
        std::printf("  [host unavailable; execute-capable selection is empty as expected]\n");
        CHECK(picked == nullptr);
    }
}

//------------------------------------------------------------------------------
// TASKING skeleton: structured error, never a fake success, never a license bypass.
//------------------------------------------------------------------------------
void test_tasking_never_fakes() {
    TEST("M17: TASKING backend returns a structured error and never fakes success");
    TaskingBackend tsk;
    ExecutionResult r = tsk.run("int main(){return 0;}");
    std::printf("  tasking: available=%d status=%s\n  diag: %s\n",
                (int)tsk.available(), to_string(r.status), tsk.diagnostics().c_str());
    CHECK(!tsk.available());                                   // no validated license in this env
    CHECK(r.status == ExecStatus::Unavailable);               // structured, honest
    CHECK(r.status != ExecStatus::Ok);                        // never faked
    CHECK(!r.ran);
    CHECK(tsk.diagnostics().find("license") != std::string::npos);   // explains why
    CHECK(!tsk.build_command("harness.c").empty());           // architecture is complete
}

//------------------------------------------------------------------------------
// GCC backend BUILDS the identical harness (proves a second real toolchain accepts it).
//------------------------------------------------------------------------------
void test_gcc_builds_identical_harness() {
    TEST("M17: the GCC backend builds the identical canonical harness");
    GccBackend gcc;
    std::printf("  gcc available=%d host_exec=%d | %s\n",
                (int)gcc.available(), (int)gcc.host_executes(), gcc.diagnostics().c_str());
    if (!gcc.available()) { std::printf("  [no gcc-family compiler; SKIP]\n"); CHECK(true); return; }
    Built b; b.build(); REQUIRE(b.ok);

    ExecutionResult r = gcc.run(b.harness);
    if (!r.compiled) std::printf("  compile log:\n%s\n", r.compile_log.c_str());
    CHECK(r.compiled);                                        // a second, independent compiler accepts it
    CHECK(r.backend_id == "gcc");
    if (gcc.host_executes()) CHECK(r.ran);                    // host gcc would also run it
    else { CHECK(!r.ran); CHECK(r.status == ExecStatus::Ok); } // cross gcc: build-only, honestly reported
}

//------------------------------------------------------------------------------
// PHASE 6: the SAME TestProject/harness runs through multiple interchangeable backends,
// switching by configuration only, never regenerating tests.
//------------------------------------------------------------------------------
void test_same_project_multiple_backends() {
    TEST("M17: identical TestProject executes/builds across backends; only the backend changes");
    HostMsvcBackend probe;
    if (!probe.available()) { std::printf("  [host backend unavailable; SKIP]\n"); CHECK(true); return; }
    Built b; b.build(); REQUIRE(b.ok);

    // The canonical project is fixed BEFORE any backend touches it. One harness, many backends.
    const std::string project_before = serialize(b.project);

    BackendManager mgr;
    mgr.register_backend(std::make_shared<HostMsvcBackend>());
    mgr.register_backend(std::make_shared<GccBackend>());
    mgr.register_backend(std::make_shared<TaskingBackend>());

    // Backend A: Host-MSVC executes and produces oracle/coverage evidence.
    ExecutionResult host = mgr.execute("host-msvc", b.harness);
    std::printf("  host-msvc : status=%s ran=%d %d/%d passed (%lldms)\n",
                to_string(host.status), (int)host.ran, host.passed_tests, host.total_tests, host.duration_ms);
    CHECK(host.ran);
    CHECK(host.status == ExecStatus::Ok);
    CHECK(host.total_tests > 0 && host.passed_tests == host.total_tests);
    CHECK(host.backend_id == "host-msvc");
    CHECK(host.stdout_text.find("CDI_COV") != std::string::npos);   // coverage evidence present

    // Backend B: GCC builds the SAME harness (execution deferred to target/sim for cross gcc).
    GccBackend* gcc = static_cast<GccBackend*>(mgr.get("gcc"));
    if (gcc && gcc->available()) {
        ExecutionResult g = mgr.execute("gcc", b.harness);
        std::printf("  gcc       : status=%s compiled=%d ran=%d (%s)\n",
                    to_string(g.status), (int)g.compiled, (int)g.ran, gcc->diagnostics().c_str());
        CHECK(g.compiled);                          // identical harness accepted by a 2nd toolchain
        CHECK(g.backend_id != host.backend_id);     // only the backend differs
    } else {
        std::printf("  gcc       : unavailable here (implementation complete)\n");
    }

    // The canonical TestProject is UNCHANGED by execution: switching backends needs no regeneration.
    const std::string project_after = serialize(b.project);
    CHECK(project_before == project_after);

    // Manager fidelity: manager-mediated execution equals a direct backend run.
    HostMsvcBackend direct;
    ExecutionResult d = direct.run(b.harness);
    CHECK(d.total_tests == host.total_tests);
    CHECK(d.passed_tests == host.passed_tests);
}

//------------------------------------------------------------------------------
// Lifecycle: unknown backend + cancellation are structured, not crashes.
//------------------------------------------------------------------------------
void test_manager_lifecycle() {
    TEST("M17: manager reports unknown backend and honors cancellation, structurally");
    BackendManager mgr;
    mgr.register_backend(std::make_shared<HostMsvcBackend>());

    ExecutionResult unknown = mgr.execute("does-not-exist", "x");
    CHECK(unknown.status == ExecStatus::Unavailable);
    CHECK(unknown.error_detail.find("does-not-exist") != std::string::npos);

    CancellationToken tok; tok.cancel();
    ExecutionResult cancelled = mgr.execute("host-msvc", "int main(){return 0;}", {}, &tok);
    CHECK(cancelled.cancelled);
    CHECK(!cancelled.ran);
    CHECK(!mgr.log().empty());     // a diagnostics trail was recorded
}

}  // namespace

void run_m17_execution_tests() {
    test_discovery_and_capabilities();
    test_capability_selection();
    test_tasking_never_fakes();
    test_gcc_builds_identical_harness();
    test_same_project_multiple_backends();
    test_manager_lifecycle();
}
