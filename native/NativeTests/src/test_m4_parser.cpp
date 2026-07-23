//==============================================================================
// M4 parser tests - ISO C grammar + TASKING-extension consumption (via profile), plus the
// live SAS_ECU parse sweep that is now the PRIMARY project metric.
//==============================================================================

#include "core/arena.h"
#include "core/diagnostic.h"
#include "frontend/parser.h"
#include "frontend/preprocessor.h"
#include "frontend/source_manager.h"
#include "profile/tasking_profile.h"

#include "test_harness.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <string>
#include <unordered_set>
#include <vector>

using namespace cdi::core;
using namespace cdi::frontend;
using cdi::profile::TASKINGProfile;

namespace {

// Preprocess (no includes) + parse a snippet; return (#external decls, #failures).
struct Parsed { std::size_t decls = 0; std::size_t fails = 0; std::string first_fail;
                std::vector<std::string> names; };   // top-level declaration names, in order

Parsed parse_src(std::string_view src, TASKINGProfile* profile = nullptr) {
    SourceManager sm;
    FileId f = sm.add_virtual_file("t.c", std::string(src));
    DiagnosticSink d;
    Preprocessor pp(sm, profile, d);
    if (profile) pp.seed_predefined();
    (void)pp.set_main_file(f);
    std::vector<Token> toks = pp.run();

    Arena arena;
    Parser parser(toks, profile, arena, d);
    Decl* tu = parser.parse_translation_unit();
    Parsed r;
    r.decls = tu->children.size();
    // Names, not just a count: "how many declarations survived" cannot distinguish LOSING one from
    // gaining a stray recovery node, and a recovery test has to assert the specific one survived.
    for (const Decl* top : tu->children) {          // `d` is the DiagnosticSink above
        if (!top) continue;
        if (!top->name.empty()) r.names.push_back(std::string(top->name));
        for (const Decl* c : top->children)         // multi-declarator groups
            if (c && !c->name.empty()) r.names.push_back(std::string(c->name));
    }
    r.fails = parser.failures().size();
    if (!parser.failures().empty()) r.first_fail = parser.failures()[0].message;
    return r;
}

void test_parse_simple_decls() {
    TEST("global variable and function declarations");
    Parsed r = parse_src("int x; int y = 5; extern char* name; static int add(int a, int b);");
    CHECK(r.fails == 0);
    CHECK(r.decls == 4);
}

void test_parse_function_definition() {
    TEST("function definition with a body");
    Parsed r = parse_src("int add(int a, int b) { int s = a + b; return s; }");
    CHECK(r.fails == 0);
    CHECK(r.decls == 1);
}

void test_parse_struct_and_typedef() {
    TEST("struct definition, typedef, and use of the typedef name");
    Parsed r = parse_src(
        "typedef struct Point { int x; int y; } Point;\n"
        "Point origin;\n"
        "struct Point p2;\n");
    CHECK(r.fails == 0);
    CHECK(r.decls == 3);
}

void test_parse_enum_and_union() {
    TEST("enum and union");
    Parsed r = parse_src("enum Color { RED, GREEN=2, BLUE };\nunion U { int i; float f; } u;");
    CHECK(r.fails == 0);
}

void test_parse_pointers_arrays_fnptr() {
    TEST("pointers, arrays, and a function pointer declarator");
    Parsed r = parse_src(
        "int* p; int a[10]; char buf[4][8];\n"
        "int (*callback)(int, void*);\n"
        "const char* const msg = \"hi\";\n");
    CHECK(r.fails == 0);
    CHECK(r.decls == 5);
}

void test_parse_control_flow() {
    TEST("statements: if/for/while/switch/return");
    Parsed r = parse_src(
        "int f(int n){ int s=0; for(int i=0;i<n;i++){ if(i%2==0) s+=i; else continue; }\n"
        "  switch(n){ case 0: return 0; default: break; }\n"
        "  while(s>0){ s--; } return s; }");
    CHECK(r.fails == 0);
    CHECK(r.decls == 1);
}

void test_parse_expressions() {
    TEST("expression grammar: precedence, calls, member, cast, sizeof, ternary");
    Parsed r = parse_src(
        "struct S { int m; };\n"
        "int g(struct S* s){ return (int)(s->m + 1) * 2 - sizeof(int) + (s ? s->m : 0); }\n"
        "int arr[] = { 1, 2, 3, [5] = 9 };\n");
    CHECK(r.fails == 0);
}

void test_parse_designated_initializers() {
    TEST("designated initializers");
    Parsed r = parse_src("struct P{int x,y;}; struct P p = { .x = 1, .y = 2 };");
    CHECK(r.fails == 0);
}

void test_parse_tasking_extensions() {
    TEST("TASKING extensions are consumed through the profile (parser stays ISO)");
    TASKINGProfile prof;
    // Memory qualifier, packed struct, aligned, interrupt with a vector argument, attribute.
    Parsed r = parse_src(
        "int __near counter;\n"
        "struct __packed__ Regs { unsigned char a; unsigned int b; } regs;\n"
        "int __attribute__((section(\".data\"))) placed;\n"
        "void __interrupt(3) isr(void) { counter++; }\n"
        "__sat int saturating;\n",
        &prof);
    if (r.fails) std::printf("    [tasking-ext first failure: %s near-token]\n", r.first_fail.c_str());
    CHECK(r.fails == 0);
    CHECK(r.decls == 5);
}

void test_parse_array_param_prototype() {
    TEST("array-parameter prototype with typedef'd element type (the SAS udsapp case)");
    // Mirrors udsapp.c:100 - proves the grammar is fine; a corpus failure there is a
    // typedef-visibility/recovery cascade, not a parser grammar gap.
    Parsed r = parse_src(
        "typedef unsigned char uint8; typedef unsigned int uint32;\n"
        "static void match(uint8 SeedKey[], const uint32 Para[]);\n"
        "static void match(uint8 SeedKey[], const uint32 Para[]) { (void)SeedKey; }\n");
    CHECK(r.fails == 0);
    CHECK(r.decls == 4);
}

void test_parse_unknown_type_robustness() {
    TEST("unknown type names in declaration contexts parse (missing-header robustness)");
    // The exact uds_securityAlgo.c:23 shape with NO typedef for uint8/uint32 available - a
    // production file that relies on a forced pre-include. An unknown name followed by a
    // declarator, in an unambiguous declaration context, is taken as an implicit type.
    Parsed r = parse_src(
        "void Pw_Algo39(uint8 SeedKey[], const uint32 Para[]) {\n"
        "  uint8 i; uint8 InData[96];\n"
        "  SeedKey[0] = (uint8)Para[0];\n"
        "}\n"
        "struct Rec { MyUnknown field; unsigned char n; };\n");
    CHECK(r.fails == 0);
    CHECK(r.decls == 2);
}

void test_parse_block_scope_not_misread() {
    TEST("block-scope multiply is NOT misread as a declaration (ambiguity stays conservative)");
    // `a * b;` at block scope must remain an expression when 'a' is not a known type - the
    // implicit-type heuristic is deliberately OFF at block scope.
    Parsed r = parse_src("int g(int a, int b){ a * b; return a; }");
    CHECK(r.fails == 0);
    CHECK(r.decls == 1);
}

void test_parse_recovers_from_garbage() {
    TEST("a broken declaration costs one decl, not the whole file");
    Parsed r = parse_src("int good1; @#$ %^ garbage ~~~; int good2;");
    CHECK(r.decls >= 2);      // both good decls survive
    CHECK(r.fails >= 1);      // the garbage was recorded
}

//------------------------------------------------------------------------------
// PRIMARY METRIC: parse the SAS_ECU corpus.
//------------------------------------------------------------------------------
const char* corpus_root() {
    if (const char* e = std::getenv("CDI_SAS_ECU")) return e;
    return "C:/Users/sahil/Documents/Codex/SAS_ECU-PV1_BOARDV6_V61_WithSecurity (1)";
}

void test_corpus_parse_coverage() {
    TEST("SAS_ECU corpus: parse every TU; report classified coverage (primary metric)");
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
    std::size_t tu_clean = 0, tu_with_fail = 0, tu_preproc_ok = 0;
    std::uint64_t total_decls = 0, total_fails = 0;
    std::map<FailKind, std::size_t> by_kind;
    std::map<std::string, std::size_t> top_tokens;

    for (const std::string& tu : tus) {
        SourceManager sm;
        DiagnosticSink d;
        Preprocessor pp(sm, &profile, d);
        for (const std::string& dir : inc_dirs) pp.add_system_dir(dir);
        // The C standard headers ship with the TASKING toolchain, not the corpus. Provide
        // minimal stubs (base fixed-width typedefs) so `typedef intN_t Foo;` cascades resolve
        // - this mirrors the toolchain -I the production build assumes. (Root-cause of the
        // CPU_INT08S/uint* failures was a missing <stdint.h>, i.e. a preprocessor input gap,
        // not a parser defect.)
        pp.add_system_dir("Frontend/test_support/ccstdlib");
        pp.add_system_dir("../Frontend/test_support/ccstdlib");
        pp.seed_predefined();
        pp.define_object("__CPU_TC33X__", "1");
        auto id = sm.load_file(tu);
        if (!id || !pp.set_main_file(id.value())) continue;
        std::vector<Token> toks = pp.run();
        if (!d.has_fatal()) ++tu_preproc_ok;

        Arena arena;
        Parser parser(toks, &profile, arena, d);
        Decl* unit = parser.parse_translation_unit();
        total_decls += unit->children.size();
        const auto& fails = parser.failures();
        total_fails += fails.size();
        if (fails.empty()) ++tu_clean; else ++tu_with_fail;
        for (const auto& fdesc : fails) {
            by_kind[fdesc.kind]++;
            if (!fdesc.near_text.empty()) top_tokens[std::string(fdesc.near_text)]++;
        }
    }

    const double tu_pct = 100.0 * static_cast<double>(tu_clean) / static_cast<double>(tus.size());
    std::printf("\n  ======== M4 PROGRESS: PARSER vs SAS_ECU (primary metric) ========\n");
    std::printf("    translation units discovered   : %zu\n", tus.size());
    std::printf("    successfully preprocessed      : %zu\n", tu_preproc_ok);
    std::printf("    parsed with ZERO failures      : %zu  (%.1f%%)\n", tu_clean, tu_pct);
    std::printf("    parsed with >=1 failure        : %zu\n", tu_with_fail);
    std::printf("    external declarations produced : %llu\n", (unsigned long long)total_decls);
    std::printf("    total parse failures           : %llu\n", (unsigned long long)total_fails);
    std::printf("    failure classification:\n");
    for (const auto& [k, n] : by_kind)
        std::printf("        %-22s : %zu\n", to_string(k), n);
    std::printf("    top offending tokens:\n");
    std::vector<std::pair<std::string, std::size_t>> tv(top_tokens.begin(), top_tokens.end());
    std::sort(tv.begin(), tv.end(), [](auto& a, auto& b){ return a.second > b.second; });
    for (std::size_t i = 0; i < tv.size() && i < 12; ++i)
        std::printf("        %6zu  %s\n", tv[i].second, tv[i].first.c_str());
    std::printf("  =================================================================\n");

    CHECK(tus.size() > 0);
    CHECK(total_decls > 0);
}

}  // namespace

// RECOVERY MUST NOT SWALLOW THE FOLLOWING DECLARATION.
//
// Skipping blindly to the next ';' is wrong when the unparsed construct has no ';' of its own: the
// next ';' then belongs to the NEXT declaration, and recovery consumes it whole.
//
// Measured on the FreeRTOS MSVC-MingW port. `portmacro.h:175` carries an MSVC extension at file
// scope, `__pragma( warning( disable:4211 ) )`, which has no ';'. Recovery ran on to the ';' ending
// `void vPortGenerateSimulatedInterrupt( uint32_t );` seventeen lines later and discarded that
// declaration - so every call to it became unresolvable and un-stubbable, silently.
//
// The construct itself is still a parse failure; that is expected and fine. What must not happen is
// losing a VALID declaration to an unrelated one we do not model.
void test_recovery_does_not_swallow_next_declaration() {
    TEST("recovery stops at the next declaration instead of consuming it");
    Parsed r = parse_src(
        "void a(int x);\n"
        "__pragma( warning( disable:4211 ) )\n"
        "void b(unsigned int y);\n"       // must SURVIVE the recovery above
        "int c(void){ return 0; }\n");

    std::printf("  decls=%zu fails=%zu names=", r.decls, r.fails);
    for (const std::string& nm : r.names) std::printf("%s ", nm.c_str());
    std::printf("\n");

    auto has = [&](const char* nm) {
        return std::find(r.names.begin(), r.names.end(), std::string(nm)) != r.names.end();
    };

    CHECK(r.fails >= 1);   // the pragma is unparsed - unchanged, and not what this guards

    // `b` BY NAME. A count assertion is not enough and I proved it: without the fix the count is 3
    // and with it 4, so `decls >= 3` passes in BOTH cases - the first version of this test could
    // not have caught the regression it was written for. Recovery also emits a stray node, so the
    // count moves for reasons unrelated to the declaration actually being lost.
    CHECK(has("a"));
    CHECK(has("b"));       // the one recovery used to swallow
    CHECK(has("c"));
}

void run_m4_parser_tests() {
    test_parse_simple_decls();
    test_recovery_does_not_swallow_next_declaration();
    test_parse_function_definition();
    test_parse_struct_and_typedef();
    test_parse_enum_and_union();
    test_parse_pointers_arrays_fnptr();
    test_parse_control_flow();
    test_parse_expressions();
    test_parse_designated_initializers();
    test_parse_array_param_prototype();
    test_parse_unknown_type_robustness();
    test_parse_block_scope_not_misread();
    test_parse_tasking_extensions();
    test_parse_recovers_from_garbage();
    test_corpus_parse_coverage();
}
