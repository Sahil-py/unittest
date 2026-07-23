//==============================================================================
// M7.5 harness EXECUTION validation - compile the generated harness with the host compiler
// (MSVC cl.exe) and RUN it, proving: it builds, it executes, the CUT executes, stub
// interactions are observable, parameters are captured, returns are configurable, and globals
// are initialised deterministically.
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

#include "test_harness.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

using namespace cdi::core;
using namespace cdi::frontend;
using namespace cdi::semantic;
using namespace cdi::analysis;
using namespace cdi::generation;
using cdi::profile::TASKINGProfile;

namespace {

struct HostCc { std::string vcvars; std::string tmp; bool ok = false; };

HostCc discover_host_cc() {
    HostCc c;
    const char* env = std::getenv("CDI_VCVARS");
    std::string vc = env ? env
        : "C:/Program Files/Microsoft Visual Studio/2022/Community/VC/Auxiliary/Build/vcvars64.bat";
    c.vcvars = vc;
    const char* tmp = std::getenv("TEMP");
    c.tmp = (tmp ? std::string(tmp) : std::string(".")) + "/cdi_m7_5";
    std::error_code ec; std::filesystem::create_directories(c.tmp, ec);
    c.ok = std::filesystem::exists(vc, ec);
    return c;
}

// Compile `source` with cl.exe and run it. Returns the process exit code (or <0 on setup
// failure); fills run_output with the harness stdout, compile_log with compiler diagnostics.
int build_and_run(const HostCc& c, const std::string& source,
                  std::string& run_output, std::string& compile_log) {
    auto bs = [](std::string s){ for (char& ch : s) if (ch == '/') ch = '\\'; return s; };
    const std::string cpath = bs(c.tmp + "/harness.c");
    const std::string bat   = bs(c.tmp + "/build_run.bat");
    const std::string clog  = bs(c.tmp + "/compile.log");
    const std::string rlog  = bs(c.tmp + "/run.log");
    { std::ofstream f(cpath, std::ios::binary); f << source; }

    std::string b;
    b += "@echo off\r\n";
    b += "cd /d \"" + bs(c.tmp) + "\"\r\n";
    b += "call \"" + bs(c.vcvars) + "\" >nul 2>&1\r\n";
    b += "cl /nologo /std:c11 /w /TC harness.c /Fe:harness.exe > compile.log 2>&1\r\n";
    b += "if errorlevel 1 exit /b 2\r\n";
    b += ".\\harness.exe > run.log 2>&1\r\n";   // explicit cwd: NoDefaultCurrentDirectoryInExePath
    b += "exit /b %errorlevel%\r\n";
    { std::ofstream f(bat, std::ios::binary); f << b; }

    int rc = std::system(("\"" + bat + "\"").c_str());
    { std::ifstream f(clog); compile_log.assign((std::istreambuf_iterator<char>(f)), {}); }
    { std::ifstream f(rlog); run_output.assign((std::istreambuf_iterator<char>(f)), {}); }
    return rc;
}

struct Pipe {
    SourceManager sm; DiagnosticSink d;
    std::vector<Token> toks;
    std::unique_ptr<Arena> arena = std::make_unique<Arena>();
    Decl* tu = nullptr;
    SemanticModel sema; ProgramModel prog;
    TASKINGProfile profile;

    void run(std::string_view src) {
        FileId f = sm.add_virtual_file("cut.c", std::string(src));
        Preprocessor pp(sm, &profile, d); pp.seed_predefined();
        (void)pp.set_main_file(f);
        toks = pp.run();
        Parser parser(toks, &profile, *arena, d);
        tu = parser.parse_translation_unit();
        Analyzer az(&profile, d); az.analyze(tu, sema);
        ProgramAnalyzer pa(sema); pa.analyze(tu, prog);
    }
    FunctionInfo* fn(std::string_view name) {
        for (auto& f : prog.functions) if (f.sym && f.sym->name == name) return &f;
        return nullptr;
    }
};

bool contains(const std::string& hay, const std::string& needle) {
    return hay.find(needle) != std::string::npos;
}

void test_harness_executes() {
    TEST("M7.5: generated harness BUILDS, EXECUTES, and its runtime is observable");
    HostCc c = discover_host_cc();
    if (!c.ok) { std::printf("  [MSVC vcvars not found; SKIP host execution]\n"); CHECK(true); return; }

    // Representative CUT: a global (read+written), an external call with recordable args, and a
    // scalar return that depends on both.
    const char* cut_src =
        "extern int __near g_counter;\n"
        "typedef struct { int lo; int hi; } Range;\n"
        "int clamp_ext(int v, int lo, int hi);\n"
        "int process(Range r, int gain) {\n"
        "    g_counter++;\n"
        "    int v = clamp_ext(gain, r.lo, r.hi);\n"
        "    return v + g_counter;\n"
        "}\n";

    Pipe p; p.run(cut_src);
    FunctionInfo* cut = p.fn("process"); REQUIRE(cut != nullptr);

    HarnessGenerator gen(p.sema, p.prog, &p.profile);
    GeneratedHarness h = gen.generate(cut, cut_src);

    // Configure the stub's return (what a test-case generator will do next milestone): make
    // clamp_ext return 42. The CUT result must then be 42 + g_counter(=1) = 43.
    const std::string marker = "/* CDI_CONFIG_SECTION: stub-return and global overrides go here */";
    std::string src = h.source;
    auto pos = src.find(marker);
    REQUIRE(pos != std::string::npos);
    src.replace(pos, marker.size(), "cdi_set_return(\"clamp_ext\", 42);");

    std::string run_out, clog;
    int rc = build_and_run(c, src, run_out, clog);

    if (rc != 0 || !contains(run_out, "CDI_HARNESS_RESULT")) {
        std::printf("  [execution failed rc=%d]\n--- compile.log ---\n%s\n--- run.log ---\n%s\n",
                    rc, clog.substr(0, 1500).c_str(), run_out.c_str());
    } else {
        std::printf("  harness ran OK:\n%s", run_out.c_str());
    }

    CHECK(rc == 0);                                             // built + ran, asserts passed
    CHECK(contains(run_out, "CDI_HARNESS_RESULT begin"));       // result reporting works
    CHECK(contains(run_out, "stub clamp_ext calls=1"));         // stub interaction observable
    CHECK(contains(run_out, "args=0,0,0"));                     // parameters captured
    CHECK(contains(run_out, "CDI_CUT_RETURN=43"));              // configurable return propagated
}

void test_harness_default_returns_are_deterministic() {
    TEST("M7.5: with NO configuration the run is deterministic (stub returns 0)");
    HostCc c = discover_host_cc();
    if (!c.ok) { std::printf("  [MSVC vcvars not found; SKIP]\n"); CHECK(true); return; }

    const char* cut_src =
        "extern int g_state;\n"
        "int fetch(void);\n"
        "int compute(int base) { g_state += 1; return base + fetch() + g_state; }\n";

    Pipe p; p.run(cut_src);
    FunctionInfo* cut = p.fn("compute"); REQUIRE(cut != nullptr);
    HarnessGenerator gen(p.sema, p.prog, &p.profile);
    GeneratedHarness h = gen.generate(cut, cut_src);

    std::string run_out, clog;
    int rc = build_and_run(c, h.source, run_out, clog);
    if (rc != 0) std::printf("  [rc=%d]\n%s\n%s\n", rc, clog.substr(0,1200).c_str(), run_out.c_str());

    // base=0, fetch()=0 (default), g_state initialised to 0 then +1 => result 1. Deterministic.
    CHECK(rc == 0);
    CHECK(contains(run_out, "stub fetch calls=1"));
    CHECK(contains(run_out, "CDI_CUT_RETURN=1"));
}

}  // namespace

void run_m7_5_execution_tests() {
    test_harness_executes();
    test_harness_default_returns_are_deterministic();
}
