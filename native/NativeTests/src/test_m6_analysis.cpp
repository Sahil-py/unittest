//==============================================================================
// M6 program-analysis tests - call graph, CFG, global read/write, indirect calls,
// reachability, external classification - plus the live SAS_ECU sweep (primary metrics).
//==============================================================================

#include "analysis/program_analyzer.h"
#include "analysis/program_model.h"
#include "core/arena.h"
#include "core/diagnostic.h"
#include "frontend/parser.h"
#include "frontend/preprocessor.h"
#include "frontend/source_manager.h"
#include "profile/tasking_profile.h"
#include "semantic/analyzer.h"

#include "test_harness.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

using namespace cdi::core;
using namespace cdi::frontend;
using namespace cdi::semantic;
using namespace cdi::analysis;
using cdi::profile::TASKINGProfile;

namespace {

struct Program {
    SourceManager sm; DiagnosticSink d;
    std::vector<Token> toks;
    std::unique_ptr<Arena> arena = std::make_unique<Arena>();
    Decl* tu = nullptr;
    SemanticModel sema;
    ProgramModel prog;

    void run(std::string_view src, TASKINGProfile* profile = nullptr) {
        FileId f = sm.add_virtual_file("t.c", std::string(src));
        Preprocessor pp(sm, profile, d);
        if (profile) pp.seed_predefined();
        (void)pp.set_main_file(f);
        toks = pp.run();
        Parser parser(toks, profile, *arena, d);
        tu = parser.parse_translation_unit();
        Analyzer az(profile, d); az.analyze(tu, sema);
        ProgramAnalyzer pa(sema); pa.analyze(tu, prog);
    }
    FunctionInfo* fn(std::string_view name) {
        for (auto& f : prog.functions) if (f.sym && f.sym->name == name) return &f;
        return nullptr;
    }
};

void test_call_graph_direct() {
    TEST("call graph: direct calls are resolved edges");
    Program p; p.run(
        "int leaf(int x){ return x+1; }\n"
        "int mid(int x){ return leaf(x) + leaf(x+1); }\n"
        "int root(void){ return mid(3); }\n");
    FunctionInfo* mid = p.fn("mid"); REQUIRE(mid != nullptr);
    CHECK(mid->direct_callees.size() == 1);           // leaf (unique)
    CHECK(mid->call_sites.size() == 2);               // two call sites
    CHECK(p.prog.stats.direct_calls_resolved == 3);   // leaf,leaf,mid
}

void test_cfg_built() {
    TEST("CFG: a function with branches yields multiple blocks and edges");
    Program p; p.run(
        "int f(int n){ int s=0; if(n>0){ s=1; } else { s=2; } while(s<n){ s++; } return s; }\n");
    FunctionInfo* f = p.fn("f"); REQUIRE(f != nullptr);
    CHECK(f->has_cfg);
    CHECK(f->cfg.block_count() >= 5);   // entry, then, else, join, loop-cond, body, exit...
    CHECK(f->cfg.edge_count() >= 5);
}

void test_global_read_write() {
    TEST("global read/write analysis");
    Program p; p.run(
        "int counter;\n"
        "void inc(void){ counter = counter + 1; }\n"
        "int get(void){ return counter; }\n");
    FunctionInfo* inc = p.fn("inc"); REQUIRE(inc != nullptr);
    CHECK(inc->writes_globals.size() == 1);   // counter written
    CHECK(inc->reads_globals.size() == 1);    // counter read (RHS)
    FunctionInfo* get = p.fn("get"); REQUIRE(get != nullptr);
    CHECK(get->reads_globals.size() == 1);
    CHECK(get->writes_globals.size() == 0);
}

void test_indirect_calls_and_candidates() {
    TEST("indirect call via function pointer; address-taken functions are candidates");
    Program p; p.run(
        "int handler_a(int x){ return x; }\n"
        "int handler_b(int x){ return -x; }\n"
        "typedef int (*Fn)(int);\n"
        "int dispatch(Fn f, int x){ return f(x); }\n"     // indirect call f(x)
        "void setup(void){ Fn h = handler_a; (void)h; h = handler_b; (void)h; }\n");
    // handler_a and handler_b are address-taken.
    CHECK(p.prog.stats.address_taken_functions == 2);
    FunctionInfo* d = p.fn("dispatch"); REQUIRE(d != nullptr);
    REQUIRE(d->call_sites.size() == 1);
    CHECK(d->call_sites[0].indirect);
    // Candidates filtered by arity (both take 1 int arg) -> both are candidates.
    CHECK(d->call_sites[0].candidates.size() == 2);
    CHECK(p.prog.stats.indirect_with_candidates >= 1);
}

void test_external_classification() {
    TEST("external dependencies: declared-not-defined + stdlib are identified/classified");
    Program p; p.run(
        "void* memcpy(void*, const void*, unsigned);\n"   // stdlib prototype (declared, no body)
        "extern int shared_state;\n"
        "void copy(void* d, const void* s, unsigned n){ memcpy(d, s, n); shared_state = 1; }\n");
    bool found_memcpy = false, found_shared = false;
    for (auto& e : p.prog.externals) {
        if (e.name == "memcpy") { found_memcpy = true; CHECK(e.kind == External::Kind::Function);
                                  CHECK(e.origin == External::Origin::StdLib); }
        if (e.name == "shared_state") { found_shared = true; CHECK(e.kind == External::Kind::Variable); }
    }
    CHECK(found_memcpy);
    CHECK(found_shared);
}

void test_reachability() {
    TEST("reachability from exported (non-static) roots");
    Program p; p.run(
        "static int helper(void){ return 1; }\n"
        "int api(void){ return helper(); }\n"          // api (exported) -> helper (reached)
        "static int dead(void){ return 2; }\n");        // static, never called -> not a root
    // api is a root; helper reached through it; dead is static & unreferenced.
    CHECK(p.prog.reachable_roots.size() == 1);          // only 'api' (non-static)
    CHECK(p.prog.stats.reachable_functions == 2);       // api + helper
}

// A `static` function whose ONLY reference is its address is still live code.
//
// Found by comparing engine output against a hand-written ground truth for FreeRTOS timers.c
// (docs/validation/groundtruth/GT-timers.md). `prvTimerTask` is static and never called directly -
// its address is handed to xTaskCreateStatic and the scheduler calls it later. Rooting only
// non-static functions and walking only direct calls therefore classified it dead, and with it the
// three helpers it alone calls: 4 of that file's 28 functions.
//
// Silent and expensive: nothing errors, those functions simply get no tests.
void test_reachability_via_address_taken() {
    TEST("a static function reached only via its address is live, and so are its callees");
    Program p; p.run(
        "static int helper(void){ return 1; }\n"
        "static int task(void){ return helper(); }\n"   // static; never CALLED, only referenced
        "typedef int (*fp_t)(void);\n"
        "fp_t api(void){ return &task; }\n"             // address taken here
        "static int dead(void){ return 2; }\n");        // genuinely unreferenced

    // api (exported) is the only root; task enters through its address, helper through task.
    CHECK(p.prog.reachable_roots.size() == 1);
    CHECK(p.prog.stats.reachable_functions == 3);       // api + task + helper, NOT dead
}

// UNRESOLVED is not INDIRECT. Both leave the callee null, and both used to increment the same
// counter - so "this code calls through function pointers" and "we could not resolve this call"
// were indistinguishable. The second is the more actionable of the two (it usually means the
// include path is wrong) and it was the one being hidden.
//
// Found on FreeRTOS timers.c: the engine reported 4 indirect calls where the source has 3. The
// 4th was an unresolved plain-name call.
void test_indirect_vs_unresolved_are_counted_separately() {
    TEST("an unresolved call is counted as unresolved, not as an indirect call");
    Program p; p.run(
        "typedef void (*cb_t)(int);\n"
        "struct S { cb_t f; };\n"
        "void via_pointer(struct S * s){ s->f(1); }\n"   // genuinely indirect
        "void via_name(void){ nowhere(2); }\n");          // never declared -> unresolved

    CHECK(p.prog.stats.indirect_sites == 1);     // only the member call
    CHECK(p.prog.stats.unresolved_sites == 1);   // only the undeclared name
}

// A `static` inside a function is global STATE with local VISIBILITY. Tracking only file-scope
// variables made such functions look pure: `prvSampleTimeNow` reads and writes a
// `static TickType_t xLastTime` and was reported as touching no globals at all - so its oracle
// claimed determinism that does not hold, and a golden baseline recorded on the first call would
// fail on the second.
void test_block_scope_statics_are_global_state() {
    TEST("a function-scope static is tracked as global state, with its owner recorded");
    Program p; p.run(
        "int tick(void);\n"
        "int sample(void){ static int last = 0; int now = tick();\n"
        "                  int rose = now > last; last = now; return rose; }\n");

    const GlobalInfo* g = nullptr;
    for (const auto& gi : p.prog.globals) if (gi.sym && gi.sym->name == "last") g = &gi;
    REQUIRE(g != nullptr);
    CHECK(g->function_scope);            // distinguishable from a file-scope global
    CHECK(!g->readers.empty());
    CHECK(!g->writers.empty());          // read AND written => state carried between calls
}

//------------------------------------------------------------------------------
// PRIMARY METRICS: program analysis of the SAS_ECU corpus.
//------------------------------------------------------------------------------
const char* corpus_root() {
    if (const char* e = std::getenv("CDI_SAS_ECU")) return e;
    return "C:/Users/sahil/Documents/Codex/SAS_ECU-PV1_BOARDV6_V61_WithSecurity (1)";
}

void test_corpus_analysis_coverage() {
    TEST("SAS_ECU corpus: program-analysis coverage (primary metrics)");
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
    AnalysisStats T{};
    std::size_t tu_ok = 0;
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
        ++tu_ok;
        const AnalysisStats& s = prog.stats;
        T.functions_defined += s.functions_defined; T.functions_declared += s.functions_declared;
        T.call_sites += s.call_sites; T.direct_calls += s.direct_calls;
        T.direct_calls_resolved += s.direct_calls_resolved;
        T.indirect_sites += s.indirect_sites; T.indirect_with_candidates += s.indirect_with_candidates;
        T.globals += s.globals; T.global_refs += s.global_refs;
        T.global_reads += s.global_reads; T.global_writes += s.global_writes;
        T.cfgs_built += s.cfgs_built; T.cfg_blocks += s.cfg_blocks; T.cfg_edges += s.cfg_edges;
        T.externals += s.externals; T.address_taken_functions += s.address_taken_functions;
        T.reachable_functions += s.reachable_functions;
        T.ext_stdlib += s.ext_stdlib; T.ext_toolchain += s.ext_toolchain;
        T.ext_project += s.ext_project; T.ext_unknown += s.ext_unknown;
    }

    auto pct = [](std::size_t a, std::size_t b){ return b ? 100.0 * (double)a/(double)b : 100.0; };
    std::printf("\n  ======== M6 PROGRESS: PROGRAM ANALYSIS vs SAS_ECU (primary metrics) ========\n");
    std::printf("    TUs analyzed                   : %zu / %zu\n", tu_ok, tus.size());
    std::printf("    functions defined / declared   : %zu / %zu\n", T.functions_defined, T.functions_declared);
    std::printf("    call sites                     : %zu\n", T.call_sites);
    std::printf("    DIRECT call resolution         : %.1f%%  (%zu/%zu)\n",
                pct(T.direct_calls_resolved, T.direct_calls), T.direct_calls_resolved, T.direct_calls);
    std::printf("    INDIRECT call sites            : %zu  (with candidates: %.1f%%, %zu)\n",
                T.indirect_sites, pct(T.indirect_with_candidates, T.indirect_sites), T.indirect_with_candidates);
    std::printf("    address-taken functions        : %zu\n", T.address_taken_functions);
    std::printf("    CFG generation coverage        : %.1f%%  (%zu/%zu defined)  blocks=%zu edges=%zu\n",
                pct(T.cfgs_built, T.functions_defined), T.cfgs_built, T.functions_defined, T.cfg_blocks, T.cfg_edges);
    std::printf("    globals                        : %zu  (refs=%zu reads=%zu writes=%zu)\n",
                T.globals, T.global_refs, T.global_reads, T.global_writes);
    std::printf("    reachable functions            : %zu\n", T.reachable_functions);
    std::printf("    EXTERNAL dependencies          : %zu  (stdlib=%zu toolchain=%zu project=%zu unknown=%zu)\n",
                T.externals, T.ext_stdlib, T.ext_toolchain, T.ext_project, T.ext_unknown);
    std::printf("  ============================================================================\n");

    CHECK(tu_ok == tus.size());
    CHECK(T.cfgs_built > 0);
    CHECK(T.call_sites > 0);
}

}  // namespace

void run_m6_analysis_tests() {
    test_call_graph_direct();
    test_cfg_built();
    test_global_read_write();
    test_indirect_calls_and_candidates();
    test_external_classification();
    test_reachability();
    test_reachability_via_address_taken();
    test_indirect_vs_unresolved_are_counted_separately();
    test_block_scope_statics_are_global_state();
    test_corpus_analysis_coverage();
}
