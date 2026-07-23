//==============================================================================
// P3 Stage 2 - S2.3 HARNESS BUILD. Proves RenderRequest -> HeaderBundle -> render -> compile ->
// CompiledExe/BuildArtifact using a REAL fixture harness. UNIT tests (command generation, dispatch map,
// header bundle) need no toolchain; INTEGRATION tests build+compile a real harness, guarded by toolchain
// availability. NO cache, NO execution, NO facade (later milestones). Compiler failures -> BuildFailure,
// never exceptions.
//==============================================================================

#include "buildorchestrator/gcc_compiler.h"
#include "buildorchestrator/harness_build.h"
#include "buildorchestrator/header_bundle_producer.h"
#include "buildorchestrator/msvc_compiler.h"

// Engine pipeline (to build a real TestProject fixture, mirroring the M17 path).
#include "analysis/program_analyzer.h"
#include "core/arena.h"
#include "core/diagnostic.h"
#include "execution/gcc_backend.h"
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
using cdi::testmodel::TestProject;
using cdi::testmodel::TestCase;
using cdi::execution::BackendConfig;

const char* kClassify =
    "int classify(int speed){\n"
    "    if (speed > 100) return 2;\n"
    "    if (speed < 0) return 0;\n"
    "    return 1;\n"
    "}\n";

// A real TestProject built through the frozen pipeline (kept alive for the duration of a test).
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
    std::filesystem::path p = std::filesystem::temp_directory_path(ec) / ("cdi_s23_" + leaf);
    return p.string();
}

BuildSignature dummy_sig() {
    BuildSignature s; s.code_hash = 1; s.toolchain_id = "host-msvc"; s.generator_version = "g"; return s;
}

// ============================ UNIT: HeaderBundle =============================

void test_s23_header_bundle_deterministic_and_coverage() {
    TEST("S2.3: make_header_bundle is deterministic and coverage flag extends the runtime");
    cdi::profile::TASKINGProfile profile;
    HeaderBundle a = make_header_bundle(profile, /*coverage=*/false);
    HeaderBundle b = make_header_bundle(profile, /*coverage=*/false);
    CHECK(a == b);                                       // deterministic
    CHECK(!a.compat.empty());
    CHECK(a.compat.find("#define") != std::string::npos);   // profile-driven content present

    HeaderBundle cov = make_header_bundle(profile, /*coverage=*/true);
    CHECK(cov.compat == a.compat);                       // compat unaffected by coverage
    CHECK(cov.runtime.size() > a.runtime.size());        // coverage runtime appended
}

// ============================ UNIT: compile commands ========================

void test_s23_msvc_command_generation() {
    TEST("S2.3: MSVC command - quoting, vcvars, /TC, /Fe output, flags, self-contained (no /I)");
    std::string bat = msvc_compile_bat("C:/work/dir", "C:/vs/vcvars64.bat", {"-DFOO"});
    CHECK(bat.find("cd /d \"C:\\work\\dir\"") != std::string::npos);        // quoted, backslashed
    CHECK(bat.find("call \"C:\\vs\\vcvars64.bat\"") != std::string::npos);
    CHECK(bat.find("/std:c11 /w /TC") != std::string::npos);
    CHECK(bat.find("-DFOO") != std::string::npos);
    CHECK(bat.find("/Fe:harness.exe") != std::string::npos);
    CHECK(bat.find("/I") == std::string::npos);                            // harness is self-contained
}

void test_s23_gcc_host_command_generation() {
    TEST("S2.3: Host GCC command - links harness.exe + winmm, no -c");
    std::string bat = gcc_compile_bat("C:/w", "C:/mingw/gcc.exe", {}, /*cross=*/false);
    CHECK(bat.find("\"C:\\mingw\\gcc.exe\" -std=c11 -w") != std::string::npos);
    CHECK(bat.find("harness.c -o harness.exe -lwinmm") != std::string::npos);
    CHECK(bat.find(" -c ") == std::string::npos);
}

void test_s23_gcc_cross_command_generation() {
    TEST("S2.3: Cross GCC command - compiles to object only, no winmm, flags honored");
    std::string bat = gcc_compile_bat("C:/w", "C:/tools/tricore-elf-gcc.exe", {"-mtc162"}, /*cross=*/true);
    CHECK(bat.find("-c harness.c -o harness.o") != std::string::npos);
    CHECK(bat.find("-lwinmm") == std::string::npos);
    CHECK(bat.find("-mtc162") != std::string::npos);
}

void test_s23_looks_cross_classification() {
    TEST("S2.3: cross-vs-host toolchain classification by path");
    CHECK(detail::looks_cross("C:/tools/tricore-elf-gcc.exe"));
    CHECK(detail::looks_cross("arm-none-eabi-gcc"));
    CHECK(!detail::looks_cross("C:/msys64/mingw64/bin/gcc.exe"));
}

// ============================ UNIT: DispatchMap =============================

void test_s23_dispatch_map_generation() {
    TEST("S2.3: DispatchMap captures identity->index in TestProject.cases order");
    TestProject p; p.source_unit = "u.c";
    TestCase a; a.cut = "f"; a.name = "t0"; p.cases.push_back(a);
    TestCase b; b.cut = "f"; b.name = "t1"; p.cases.push_back(b);
    DispatchMap m = dispatch_map_for(p);
    REQUIRE(m.size() == 2u);
    auto i0 = m.index_of(TestIdentity{"u.c", "f", "t0"});
    auto i1 = m.index_of(TestIdentity{"u.c", "f", "t1"});
    REQUIRE(i0.has_value() && i1.has_value());
    CHECK(*i0 == 0);
    CHECK(*i1 == 1);
    CHECK(!m.index_of(TestIdentity{"u.c", "f", "missing"}).has_value());
}

// ============================ UNIT: build failure mapping ===================

void test_s23_build_failure_config_on_bad_vcvars() {
    TEST("S2.3: an unavailable toolchain -> BuildFailure(Config), never an exception");
    Fixture fx; fx.build(); REQUIRE(fx.ok);
    HeaderBundle hb = make_header_bundle(fx.profile, false);
    RenderRequest rr; rr.project = &fx.project; rr.coverage_enabled = false;

    MsvcHarnessCompiler msvc;
    BackendConfig cfg; cfg.vcvars_path = "C:/definitely/not/here/vcvars.bat";   // forces unavailable
    BuildOutcome out = build_harness(rr, hb, msvc, cfg, dummy_sig(), work_under("badvc"));
    REQUIRE(!out.has_value());
    CHECK(out.error().stage == BuildFailure::Stage::Config);
    CHECK(out.error().message.find("unavailable") != std::string::npos);
}

// ============================ INTEGRATION: real build =======================

void test_s23_integration_msvc() {
    TEST("S2.3 [integration]: MSVC renders + compiles a real harness -> valid BuildArtifact");
    if (!cdi::testmodel::HostMsvcBackend().available()) {
        std::printf("  [host cl.exe unavailable; SKIP]\n"); CHECK(true); return;
    }
    Fixture fx; fx.build(); REQUIRE(fx.ok);
    HeaderBundle hb = make_header_bundle(fx.profile, false);
    RenderRequest rr; rr.project = &fx.project; rr.coverage_enabled = false;

    // Render is non-empty (self-contained harness).
    CHECK(!render_harness(rr, hb).empty());

    MsvcHarnessCompiler msvc;
    BackendConfig cfg;   // default vcvars
    BuildOutcome out = build_harness(rr, hb, msvc, cfg, dummy_sig(), work_under("msvc"));
    if (!out.has_value()) std::printf("  build failed [%s]: %s\n", out.error().stage_name(), out.error().log.c_str());
    REQUIRE(out.has_value());
    const BuildArtifact& art = out.value();
    CHECK(!art.exe_path.empty());
    CHECK(std::filesystem::exists(art.exe_path));                     // the executable really exists
    CHECK(art.host_executes);
    CHECK(art.dispatch_map.size() == fx.project.cases.size());        // DispatchMap valid
    CHECK(art.signature.toolchain_id == "host-msvc");
}

void test_s23_integration_msvc_compile_error_no_throw() {
    TEST("S2.3 [integration]: a garbage source fails to compile with an error, not an exception");
    if (!cdi::testmodel::HostMsvcBackend().available()) {
        std::printf("  [host cl.exe unavailable; SKIP]\n"); CHECK(true); return;
    }
    MsvcHarnessCompiler msvc;
    BackendConfig cfg;
    auto r = msvc.compile("this is not valid C @@@ int main(", cfg, work_under("msvc_bad"));
    REQUIRE(!r.has_value());
    CHECK(r.error() == cdi::core::Status::IoError);   // compile failed, reported - not thrown
}

void test_s23_integration_gcc() {
    TEST("S2.3 [integration]: GCC (host or cross) builds the identical harness -> valid BuildArtifact");
    cdi::execution::GccBackend gb;
    if (!gb.available()) { std::printf("  [no gcc-family compiler; SKIP]\n"); CHECK(true); return; }
    Fixture fx; fx.build(); REQUIRE(fx.ok);
    HeaderBundle hb = make_header_bundle(fx.profile, false);
    RenderRequest rr; rr.project = &fx.project; rr.coverage_enabled = false;

    GccHarnessCompiler gcc;
    BackendConfig cfg; cfg.compiler_path = gb.compiler_path();
    BuildOutcome out = build_harness(rr, hb, gcc, cfg, dummy_sig(), work_under("gcc"));
    if (!out.has_value()) std::printf("  gcc build failed [%s]: %s\n", out.error().stage_name(), out.error().log.c_str());
    REQUIRE(out.has_value());
    const BuildArtifact& art = out.value();
    CHECK(!art.exe_path.empty());
    CHECK(std::filesystem::exists(art.exe_path));            // .exe (host) or .o (cross) exists
    CHECK(art.host_executes == gb.host_executes());
    CHECK(art.dispatch_map.size() == fx.project.cases.size());
}

}  // namespace

void run_p3_s2_harness_build_tests() {
    test_s23_header_bundle_deterministic_and_coverage();
    test_s23_msvc_command_generation();
    test_s23_gcc_host_command_generation();
    test_s23_gcc_cross_command_generation();
    test_s23_looks_cross_classification();
    test_s23_dispatch_map_generation();
    test_s23_build_failure_config_on_bad_vcvars();
    test_s23_integration_msvc();
    test_s23_integration_msvc_compile_error_no_throw();
    test_s23_integration_gcc();
}
