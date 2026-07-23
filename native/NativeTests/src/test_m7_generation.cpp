//==============================================================================
// M7 harness-generation tests - C type printer, stub/driver generation, and REAL compilation
// of a generated harness with tricore-elf-gcc ("generated code builds"). Plus a corpus sweep
// measuring generation completeness across SAS_ECU functions.
//==============================================================================

#include "analysis/program_analyzer.h"
#include "core/arena.h"
#include "core/diagnostic.h"
#include "frontend/parser.h"
#include "frontend/preprocessor.h"
#include "frontend/source_manager.h"
#include "generation/c_printer.h"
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
#include <unordered_set>
#include <vector>

using namespace cdi::core;
using namespace cdi::frontend;
using namespace cdi::semantic;
using namespace cdi::analysis;
using namespace cdi::generation;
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
};

// --- Build a Type quickly for printer tests (via a tiny parse). ---
const Type* type_of_global(Pipe& p, std::string_view name) {
    Symbol* s = p.sema.file_scope()->lookup_ordinary(name);
    return s ? s->type : nullptr;
}

void test_c_printer_declarators() {
    TEST("C declarator printer handles pointers, arrays, function pointers");
    Pipe p; p.run(
        "int a; int* b; int c[4]; char* d[3];\n"
        "int (*fp)(int, char*);\n"
        "int *gp(void);\n"
        "const char* e;\n");
    CHECK(format_decl(type_of_global(p, "a"), "a") == "int a");
    CHECK(format_decl(type_of_global(p, "b"), "b") == "int *b");
    CHECK(format_decl(type_of_global(p, "c"), "c") == "int c[4]");
    CHECK(format_decl(type_of_global(p, "d"), "d") == "char *d[3]");
    // Parser P1: a parenthesised pointer declarator is modelled EXACTLY, and is distinct from a
    // function that returns a pointer. `int (*fp)(int, char*)` is a POINTER to function; `int
    // *gp(void)` is a function returning int*. Before P1 the parser bound the '*' to the return
    // type in both, collapsing the distinction.
    CHECK(format_decl(type_of_global(p, "fp"), "fp") == "int (*fp)(int, char *)");
    CHECK(format_decl(type_of_global(p, "gp"), "gp") == "int *gp(void)");
    CHECK(format_decl(type_of_global(p, "e"), "e") == "const char *e");
}

void test_gen_stub_and_driver_text() {
    TEST("stub + driver text is generated for a CUT with externals");
    Pipe p; p.run(
        "extern int g_state;\n"
        "int ext_helper(int x);\n"
        "int compute(int a, int b) { g_state += 1; return ext_helper(a) + b + g_state; }\n");
    FunctionInfo* cut = p.fn("compute"); REQUIRE(cut != nullptr);
    HarnessGenerator gen(p.sema, p.prog, &p.profile);
    GeneratedHarness h = gen.generate(cut);
    CHECK(h.stub_count >= 1);                          // ext_helper stubbed
    CHECK(h.global_defs >= 1);                         // g_state storage
    CHECK(h.driver.find("compute(") != std::string::npos);
    CHECK(h.stubs.find("ext_helper") != std::string::npos);
    CHECK(h.cut_signature_ok);
}

//------------------------------------------------------------------------------
// The real deal: generate a harness and COMPILE it with tricore-elf-gcc.
//------------------------------------------------------------------------------
struct Gcc { std::string cc; std::string tmp; bool ok = false; };

Gcc discover_gcc() {
    Gcc g;
    const char* env = std::getenv("CDI_TRICORE_GCC");
    std::string base = env ? env
        : "C:/Infineon/AURIX-Studio-1.10.36/tools/Compilers/tricore-gcc11/bin";
    g.cc = base + "/tricore-elf-gcc.exe";
    const char* tmp = std::getenv("TEMP");
    g.tmp = (tmp ? std::string(tmp) : std::string(".")) + "/cdi_m7";
    std::error_code ec; std::filesystem::create_directories(g.tmp, ec);
    g.ok = std::filesystem::exists(g.cc, ec);
    return g;
}

bool compile_source(const Gcc& g, const std::string& source, std::string& errlog) {
    auto bs = [](std::string s){ for (char& c : s) if (c == '/') c = '\\'; return s; };
    const std::string cpath = g.tmp + "/harness.c";
    const std::string opath = g.tmp + "/harness.o";
    const std::string epath = g.tmp + "/harness.err";
    { std::ofstream f(cpath, std::ios::binary); f << source; }
    // -c: compile the single TU to an object (proves it builds; no fragile freestanding link).
    std::string cmd = "\"" + bs(g.cc) + "\" -mtc18 -w -c \"" + bs(cpath) + "\" -o \"" +
                      bs(opath) + "\" 2> \"" + bs(epath) + "\"";
    // Windows std::system: the WHOLE command must be wrapped in quotes when it begins with a
    // quoted program path, or cmd.exe mis-parses it ("filename syntax is incorrect").
    int rc = std::system(("\"" + cmd + "\"").c_str());
    std::ifstream ef(epath); errlog.assign((std::istreambuf_iterator<char>(ef)), {});
    return rc == 0;
}

void test_generated_harness_compiles() {
    TEST("GENERATED HARNESS BUILDS: CUT + stubs + driver compile with tricore-elf-gcc");
    Gcc g = discover_gcc();
    if (!g.ok) { std::printf("  [tricore-elf-gcc not found; SKIP build validation]\n"); CHECK(true); return; }

    // A representative CUT: TASKING memory qualifier, a global, an external call, a struct param.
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
    GeneratedHarness h = gen.generate(cut, cut_src);   // embed the CUT for a self-contained build

    std::string err;
    bool built = compile_source(g, h.source, err);
    if (!built) {
        std::printf("  [harness FAILED to compile]\n---- source ----\n%s\n---- errors ----\n%s\n",
                    h.source.c_str(), err.c_str());
    } else {
        std::printf("  generated harness compiled OK (%zu stubs, %zu global defs)\n",
                    h.stub_count, h.global_defs);
    }
    CHECK(built);
}

//------------------------------------------------------------------------------
// Corpus sweep: generation completeness across representative SAS_ECU functions.
//------------------------------------------------------------------------------
const char* corpus_root() {
    if (const char* e = std::getenv("CDI_SAS_ECU")) return e;
    return "C:/Users/sahil/Documents/Codex/SAS_ECU-PV1_BOARDV6_V61_WithSecurity (1)";
}

void test_corpus_generation_coverage() {
    TEST("SAS_ECU corpus: harness-generation completeness (functions/stubs/drivers)");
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
        const auto ext = it->path().extension().string();
        if (ext == ".h") {
            fs::path dir = it->path().parent_path();
            for (int up = 0; up < 3 && !dir.empty(); ++up) {
                std::string s = dir.string();
                if (seen.insert(s).second) inc_dirs.push_back(s);
                dir = dir.parent_path();
            }
        } else if (ext == ".c") tus.push_back(it->path().string());
    }
    if (tus.empty()) { std::printf("  [no TUs; SKIP]\n"); CHECK(true); return; }

    TASKINGProfile profile;
    std::size_t cut_candidates = 0, drivers_ok = 0, stubs_total = 0, stubs_with_proto = 0;
    std::size_t harnesses_complete = 0, unsupported = 0;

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

        HarnessGenerator gen(sema, prog, &profile);
        // Generate a harness per DEFINED function (the CUT candidates in this TU).
        for (auto& fi : prog.functions) {
            if (!fi.defined) continue;
            ++cut_candidates;
            GeneratedHarness h = gen.generate(&fi);   // prototype-only (not embedding source)
            if (h.cut_signature_ok) ++drivers_ok;
            stubs_total += h.stub_count;
            if (h.complete) ++harnesses_complete;
            unsupported += h.unsupported.size();
        }
        (void)stubs_with_proto;
    }

    auto pct = [](std::size_t a, std::size_t b){ return b ? 100.0*(double)a/(double)b : 100.0; };
    std::printf("\n  ======== M7 PROGRESS: HARNESS GENERATION vs SAS_ECU ========\n");
    std::printf("    CUT candidates (defined fns)   : %zu\n", cut_candidates);
    std::printf("    drivers generated              : %.1f%%  (%zu/%zu)\n",
                pct(drivers_ok, cut_candidates), drivers_ok, cut_candidates);
    std::printf("    complete harnesses             : %.1f%%  (%zu/%zu)\n",
                pct(harnesses_complete, cut_candidates), harnesses_complete, cut_candidates);
    std::printf("    stubs generated (total)        : %zu\n", stubs_total);
    std::printf("    unsupported render constructs  : %zu\n", unsupported);
    std::printf("  ============================================================\n");

    CHECK(cut_candidates > 0);
    CHECK(drivers_ok > 0);
}

}  // namespace

void run_m7_generation_tests() {
    test_c_printer_declarators();
    test_gen_stub_and_driver_text();
    test_generated_harness_compiles();
    test_corpus_generation_coverage();
}
