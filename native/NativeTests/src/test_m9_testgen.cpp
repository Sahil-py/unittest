//==============================================================================
// M9 executable test generation - turn Test Plans into a compilable, runnable multi-test
// harness; verify generation, traceability, and (via host cl.exe) that generated tests
// compile, execute, and pass. Plus a corpus generation sweep.
//==============================================================================

#include "analysis/program_analyzer.h"
#include "core/arena.h"
#include "core/diagnostic.h"
#include "frontend/parser.h"
#include "frontend/preprocessor.h"
#include "frontend/source_manager.h"
#include "profile/tasking_profile.h"
#include "semantic/analyzer.h"
#include "strategy/strategy_engine.h"
#include "testgen/test_generator.h"

#include "test_harness.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

using namespace cdi::core;
using namespace cdi::frontend;
using namespace cdi::semantic;
using namespace cdi::analysis;
using namespace cdi::strategy;
using namespace cdi::testgen;
using cdi::profile::TASKINGProfile;

namespace {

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
    TestSuite gen(std::string_view name, std::string_view src) {
        StrategyEngine eng(sema, prog); StrategyStats st{};
        TestPlan plan = eng.analyze(*fn(name), st);
        TestGenerator tg(sema, prog, &profile); TestGenStats gs{};
        return tg.generate(*fn(name), plan, src, gs);
    }
};

bool contains(const std::string& h, const std::string& n) { return h.find(n) != std::string::npos; }

// --- host build+run (MSVC cl.exe via vcvars) ---
struct HostCc { std::string vcvars, tmp; bool ok = false; };
HostCc discover() {
    HostCc c;
    const char* env = std::getenv("CDI_VCVARS");
    c.vcvars = env ? env
        : "C:/Program Files/Microsoft Visual Studio/2022/Community/VC/Auxiliary/Build/vcvars64.bat";
    const char* tmp = std::getenv("TEMP");
    c.tmp = (tmp ? std::string(tmp) : ".") + "/cdi_m9";
    std::error_code ec; std::filesystem::create_directories(c.tmp, ec);
    c.ok = std::filesystem::exists(c.vcvars, ec);
    return c;
}
int build_run(const HostCc& c, const std::string& src, std::string& out, std::string& clog) {
    auto bs = [](std::string s){ for (char& ch : s) if (ch=='/') ch='\\'; return s; };
    { std::ofstream f(bs(c.tmp + "/suite.c"), std::ios::binary); f << src; }
    std::string b = "@echo off\r\ncd /d \"" + bs(c.tmp) + "\"\r\n";
    b += "call \"" + bs(c.vcvars) + "\" >nul 2>&1\r\n";
    b += "cl /nologo /std:c11 /w /TC suite.c /Fe:suite.exe > compile.log 2>&1\r\n";
    b += "if errorlevel 1 exit /b 2\r\n.\\suite.exe > run.log 2>&1\r\nexit /b %errorlevel%\r\n";
    { std::ofstream f(bs(c.tmp + "/br.bat"), std::ios::binary); f << b; }
    int rc = std::system(("\"" + bs(c.tmp + "/br.bat") + "\"").c_str());
    { std::ifstream f(bs(c.tmp+"/run.log")); out.assign((std::istreambuf_iterator<char>(f)),{}); }
    { std::ifstream f(bs(c.tmp+"/compile.log")); clog.assign((std::istreambuf_iterator<char>(f)),{}); }
    return rc;
}

void test_gen_boundary_tests() {
    TEST("boundary requirement -> one executable test per {k-1,k,k+1}");
    const char* src = "int limit(int speed){ if (speed > 100) return 1; return 0; }";
    Pipe p; p.run(src);
    TestSuite s = p.gen("limit", src);
    // At least the three boundary values appear as distinct tests.
    int boundary = 0;
    for (auto& t : s.tests) if (t.category == TestCategory::Boundary) ++boundary;
    CHECK(boundary >= 3);
    // Traceability: every test links to a requirement.
    for (auto& t : s.tests) CHECK(!t.requirement.empty());
    CHECK(contains(s.source, "CDI TEST MANIFEST"));
}

void test_gen_enum_tests() {
    TEST("enum requirement -> one test per enumerator");
    const char* src = "enum Mode{OFF,ON,AUTO}; int f(enum Mode m){ return (int)m; }";
    Pipe p; p.run(src);
    TestSuite s = p.gen("f", src);
    bool off=false,on=false,auto_=false;
    for (auto& t : s.tests) {
        if (t.value=="OFF") off=true; if (t.value=="ON") on=true; if (t.value=="AUTO") auto_=true;
    }
    CHECK(off); CHECK(on); CHECK(auto_);
}

void test_gen_metadata_traceability() {
    TEST("each generated test carries requirement/category/oracle metadata");
    const char* src =
        "extern int g;\nint svc(int);\n"
        "int work(int x){ g = x; if (x > 5) return svc(x); return 0; }\n";
    Pipe p; p.run(src);
    TestSuite s = p.gen("work", src);
    CHECK(!s.tests.empty());
    for (auto& t : s.tests) {
        CHECK(t.id > 0);
        CHECK(!t.name.empty());
    }
    CHECK(contains(s.source, "oracle="));      // metadata rendered in source
    CHECK(contains(s.source, "traces-to:"));
}

void test_generated_suite_compiles_and_runs() {
    TEST("M9: generated multi-test suite BUILDS, RUNS, and all tests PASS (host)");
    HostCc c = discover();
    if (!c.ok) { std::printf("  [MSVC vcvars not found; SKIP]\n"); CHECK(true); return; }

    const char* src =
        "extern int g_out;\n"
        "int svc_read(int id);\n"
        "int classify(int speed, int mode) {\n"
        "    g_out = mode;\n"
        "    if (speed > 100) return svc_read(mode) + 1;\n"
        "    if (speed < 0) return -1;\n"
        "    return 0;\n"
        "}\n";
    Pipe p; p.run(src);
    TestSuite s = p.gen("classify", src);
    REQUIRE(!s.tests.empty());

    std::string out, clog;
    int rc = build_run(c, s.source, out, clog);
    if (rc != 0 || !contains(out, "CDI_TESTS")) {
        std::printf("  [suite failed rc=%d]\n--- compile ---\n%s\n--- run ---\n%s\n",
                    rc, clog.substr(0,1500).c_str(), out.c_str());
    } else {
        // Print the total=passed summary line.
        auto pos = out.find("CDI_TESTS");
        std::printf("  %zu tests generated; %s", s.tests.size(), out.substr(pos).c_str());
    }
    CHECK(rc == 0);                              // suite ran and every test passed
    CHECK(contains(out, "CDI_TESTS total="));
    // All generated tests report PASS (smoke/crash-guarded execution).
    CHECK(!contains(out, "FAIL"));
}

//------------------------------------------------------------------------------
const char* corpus_root() {
    if (const char* e = std::getenv("CDI_SAS_ECU")) return e;
    return "C:/Users/sahil/Documents/Codex/SAS_ECU-PV1_BOARDV6_V61_WithSecurity (1)";
}

void test_corpus_testgen_coverage() {
    TEST("SAS_ECU corpus: executable-test generation metrics");
    namespace fs = std::filesystem;
    CDI_SKIP_UNLESS_CORPUS();
    const std::string root = corpus_root();
    std::error_code ec;
    if (!fs::exists(root, ec)) { std::printf("  [corpus not found; SKIP]\n"); CHECK(true); return; }

    std::vector<std::string> inc_dirs, tus;
    std::unordered_set<std::string> seen;
    for (auto it = fs::recursive_directory_iterator(root, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        if (!it->is_regular_file(ec)) continue;
        const auto e = it->path().extension().string();
        if (e == ".h") { fs::path d = it->path().parent_path();
            for (int u=0;u<3&&!d.empty();++u){ std::string x=d.string(); if(seen.insert(x).second) inc_dirs.push_back(x); d=d.parent_path(); } }
        else if (e == ".c") tus.push_back(it->path().string());
    }
    if (tus.empty()) { std::printf("  [no TUs; SKIP]\n"); CHECK(true); return; }

    TASKINGProfile profile;
    TestGenStats T{};
    std::size_t suites = 0;
    for (const std::string& tu : tus) {
        SourceManager sm; DiagnosticSink d;
        Preprocessor pp(sm, &profile, d);
        for (const std::string& dir : inc_dirs) pp.add_system_dir(dir);
        pp.add_system_dir("Frontend/test_support/ccstdlib");
        pp.add_system_dir("../Frontend/test_support/ccstdlib");
        pp.seed_predefined(); pp.define_object("__CPU_TC33X__", "1");
        auto id = sm.load_file(tu);
        if (!id || !pp.set_main_file(id.value())) continue;
        std::vector<Token> toks = pp.run();
        Arena arena; Parser parser(toks, &profile, arena, d);
        Decl* unit = parser.parse_translation_unit();
        SemanticModel sema; Analyzer az(&profile, d); az.analyze(unit, sema);
        ProgramModel prog; ProgramAnalyzer pa(sema); pa.analyze(unit, prog);
        StrategyEngine eng(sema, prog);
        TestGenerator tg(sema, prog, &profile);
        for (auto& fi : prog.functions) {
            if (!fi.defined) continue;
            StrategyStats ss{};
            TestPlan plan = eng.analyze(fi, ss);
            TestSuite s = tg.generate(fi, plan, {}, T);
            ++suites;
        }
    }

    std::printf("\n  ======== M9 PROGRESS: EXECUTABLE TEST GENERATION vs SAS_ECU ========\n");
    std::printf("    functions (CUTs)               : %zu\n", T.functions);
    std::printf("    test suites generated          : %zu\n", suites);
    std::printf("    executable tests generated     : %zu\n", T.tests);
    std::printf("    tests with traceability        : %zu  (%.1f%%)\n",
                T.traced, T.tests ? 100.0*(double)T.traced/(double)T.tests : 0.0);
    std::printf("    unsupported requirements       : %zu\n", T.unsupported_reqs);
    std::printf("    tests by category (boundary=%zu enum=%zu null=%zu switch=%zu bool=%zu):\n",
                T.by_category[(int)TestCategory::Boundary],
                T.by_category[(int)TestCategory::EnumCase],
                T.by_category[(int)TestCategory::NullHandling],
                T.by_category[(int)TestCategory::Switch],
                T.by_category[(int)TestCategory::BooleanValue]);
    std::printf("  ====================================================================\n");

    CHECK(T.tests > 0);
    CHECK(T.traced == T.tests);   // every generated test traces to a requirement
}

}  // namespace

void run_m9_testgen_tests() {
    test_gen_boundary_tests();
    test_gen_enum_tests();
    test_gen_metadata_traceability();
    test_generated_suite_compiles_and_runs();
    test_corpus_testgen_coverage();
}
