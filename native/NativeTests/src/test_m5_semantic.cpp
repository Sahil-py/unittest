//==============================================================================
// M5 semantic analysis tests - symbol/scope/typedef/tag/member/reference resolution, plus
// the live SAS_ECU sweep (primary metric: TUs with successful semantic analysis).
//==============================================================================

#include "core/arena.h"
#include "core/diagnostic.h"
#include "frontend/parser.h"
#include "frontend/preprocessor.h"
#include "frontend/source_manager.h"
#include "profile/tasking_profile.h"
#include "semantic/analyzer.h"
#include "semantic/semantic_model.h"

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
using cdi::profile::TASKINGProfile;

namespace {

// Full pipeline over a snippet: preprocess -> parse -> analyze. Holds everything alive.
struct Analyzed {
    SourceManager sm;
    DiagnosticSink d;
    std::vector<Token> toks;
    std::unique_ptr<Arena> arena = std::make_unique<Arena>();
    Decl* tu = nullptr;
    SemanticModel model;
    const SemanticStats* stats = nullptr;

    void run(std::string_view src, TASKINGProfile* profile) {
        FileId f = sm.add_virtual_file("t.c", std::string(src));
        Preprocessor pp(sm, profile, d);
        if (profile) pp.seed_predefined();
        (void)pp.set_main_file(f);
        toks = pp.run();
        Parser parser(toks, profile, *arena, d);
        tu = parser.parse_translation_unit();
        Analyzer az(profile, d);
        az.analyze(tu, model);
        stats = &model.stats();
    }
    Scope* file() { return model.file_scope(); }
};

void test_sema_typedef_resolution() {
    TEST("typedef declares a symbol and later references resolve to it");
    Analyzed a; a.run("typedef int MyInt; MyInt x; MyInt y;", nullptr);
    Symbol* td = a.file()->lookup_ordinary("MyInt");
    REQUIRE(td != nullptr);
    CHECK(td->kind == SymbolKind::Typedef);
    // The two MyInt references both resolved.
    CHECK(a.stats->type_refs_resolved == a.stats->type_refs);
    CHECK(a.stats->type_refs >= 2);
}

void test_sema_struct_members() {
    TEST("struct members resolve; a.field binds to the field symbol");
    Analyzed a; a.run(
        "struct Point { int x; int y; };\n"
        "int get(struct Point* p) { return p->x + p->y; }\n", nullptr);
    Symbol* tag = a.file()->lookup_tag("Point");
    REQUIRE(tag != nullptr);
    CHECK(tag->kind == SymbolKind::Struct);
    REQUIRE(tag->members != nullptr);
    CHECK(tag->members->find_ordinary_local("x") != nullptr);
    CHECK(tag->members->find_ordinary_local("y") != nullptr);
    // p->x and p->y both resolved.
    CHECK(a.stats->members == 2);
    CHECK(a.stats->members_resolved == 2);
}

void test_sema_enum_values() {
    TEST("enum constants are bound with evaluated values");
    Analyzed a; a.run("enum E { A, B = 5, C, D = C + 2 };", nullptr);
    Symbol* A = a.file()->lookup_ordinary("A");
    Symbol* B = a.file()->lookup_ordinary("B");
    Symbol* C = a.file()->lookup_ordinary("C");
    Symbol* D = a.file()->lookup_ordinary("D");
    REQUIRE(A && B && C && D);
    CHECK(A->const_value == 0);
    CHECK(B->const_value == 5);
    CHECK(C->const_value == 6);
    CHECK(D->const_value == 8);
}

void test_sema_function_and_call_binding() {
    TEST("function declarations bind; calls resolve to the function symbol");
    Analyzed a; a.run(
        "int add(int a, int b) { return a + b; }\n"
        "int use(void) { return add(1, 2); }\n", nullptr);
    Symbol* add = a.file()->lookup_ordinary("add");
    REQUIRE(add != nullptr);
    CHECK(add->kind == SymbolKind::Function);
    CHECK(add->defined);
    CHECK(a.stats->calls == 1);
    CHECK(a.stats->calls_resolved == 1);
}

void test_sema_scope_shadowing() {
    TEST("a block-scope variable shadows a file-scope one");
    Analyzed a; a.run(
        "int v; int f(void){ int v; return v; }\n", nullptr);
    // The inner 'v' reference resolves (to the local); both idents counted.
    CHECK(a.stats->idents_resolved == a.stats->idents);
    CHECK(a.stats->idents >= 1);
}

void test_sema_unresolved_is_reported() {
    TEST("an undeclared identifier is reported, not silently resolved");
    Analyzed a; a.run("int f(void){ return undeclared_thing + 1; }", nullptr);
    CHECK(a.stats->idents >= 1);
    CHECK(a.stats->idents_resolved < a.stats->idents);   // the unknown one did not resolve
    CHECK(a.stats->diagnostics >= 1);
}

void test_sema_unknown_type_unresolved() {
    TEST("parser's implicit-unknown type is an UNRESOLVED type ref, not a fake resolution");
    Analyzed a; a.run("void f(uint8 buf[]) { (void)buf; }", nullptr);
    // uint8 has no typedef here -> the type reference is unresolved (reported), not counted
    // as resolved.
    CHECK(a.stats->type_refs >= 1);
    CHECK(a.stats->type_refs_resolved < a.stats->type_refs);
    CHECK(a.stats->diagnostics >= 1);
}

void test_sema_typedef_struct_member_chain() {
    TEST("member resolution through a typedef'd struct pointer");
    Analyzed a; a.run(
        "typedef struct S { int m; } S;\n"
        "int g(S* s){ return s->m; }\n", nullptr);
    CHECK(a.stats->members == 1);
    CHECK(a.stats->members_resolved == 1);
}

//------------------------------------------------------------------------------
// PRIMARY METRIC: semantic analysis of the SAS_ECU corpus.
//------------------------------------------------------------------------------
const char* corpus_root() {
    if (const char* e = std::getenv("CDI_SAS_ECU")) return e;
    return "C:/Users/sahil/Documents/Codex/SAS_ECU-PV1_BOARDV6_V61_WithSecurity (1)";
}

void test_corpus_semantic_coverage() {
    TEST("SAS_ECU corpus: semantic analysis coverage (primary metric)");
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
    std::size_t tu_analyzed = 0, tu_fully_typed = 0;
    std::uint64_t type_refs = 0, type_res = 0, idents = 0, id_res = 0,
                  members = 0, mem_res = 0, calls = 0, call_res = 0,
                  typedefs = 0, tags = 0, symbols = 0, diags = 0;
    std::unordered_set<std::string> unresolved;

    for (const std::string& tu : tus) {
        SourceManager sm;
        DiagnosticSink d;
        Preprocessor pp(sm, &profile, d);
        for (const std::string& dir : inc_dirs) pp.add_system_dir(dir);
        pp.add_system_dir("Frontend/test_support/ccstdlib");
        pp.add_system_dir("../Frontend/test_support/ccstdlib");
        pp.seed_predefined();
        pp.define_object("__CPU_TC33X__", "1");
        auto id = sm.load_file(tu);
        if (!id || !pp.set_main_file(id.value())) continue;
        std::vector<Token> toks = pp.run();

        Arena arena;
        Parser parser(toks, &profile, arena, d);
        Decl* unit = parser.parse_translation_unit();

        SemanticModel model;
        Analyzer az(&profile, d);
        az.analyze(unit, model);
        ++tu_analyzed;

        const SemanticStats& s = model.stats();
        type_refs += s.type_refs; type_res += s.type_refs_resolved;
        idents += s.idents; id_res += s.idents_resolved;
        members += s.members; mem_res += s.members_resolved;
        calls += s.calls; call_res += s.calls_resolved;
        typedefs += s.typedefs; tags += s.tags; symbols += s.symbols; diags += s.diagnostics;
        if (s.type_refs == s.type_refs_resolved) ++tu_fully_typed;
        for (const auto& u : s.unresolved) unresolved.insert(u);
    }

    auto pct = [](std::uint64_t a, std::uint64_t b) { return b ? 100.0 * (double)a / (double)b : 100.0; };
    std::printf("\n  ======== M5 PROGRESS: SEMANTICS vs SAS_ECU (primary metric) ========\n");
    std::printf("    translation units analyzed     : %zu / %zu\n", tu_analyzed, tus.size());
    std::printf("    TUs fully type-resolved        : %zu  (%.1f%%)\n",
                tu_fully_typed, pct(tu_fully_typed, tus.size()));
    std::printf("    symbols bound                  : %llu\n", (unsigned long long)symbols);
    std::printf("    typedefs declared              : %llu\n", (unsigned long long)typedefs);
    std::printf("    tags defined (struct/union/enum): %llu\n", (unsigned long long)tags);
    std::printf("    type-ref resolution            : %.1f%%  (%llu/%llu)\n",
                pct(type_res, type_refs), (unsigned long long)type_res, (unsigned long long)type_refs);
    std::printf("    identifier (symbol) resolution : %.1f%%  (%llu/%llu)\n",
                pct(id_res, idents), (unsigned long long)id_res, (unsigned long long)idents);
    std::printf("    struct-member resolution       : %.1f%%  (%llu/%llu)\n",
                pct(mem_res, members), (unsigned long long)mem_res, (unsigned long long)members);
    std::printf("    function-call resolution       : %.1f%%  (%llu/%llu)\n",
                pct(call_res, calls), (unsigned long long)call_res, (unsigned long long)calls);
    std::printf("    semantic diagnostics           : %llu\n", (unsigned long long)diags);
    std::printf("    distinct unresolved symbols    : %zu\n", unresolved.size());
    std::printf("  ====================================================================\n");

    CHECK(tu_analyzed == tus.size());
    CHECK(symbols > 0);
}

}  // namespace

void run_m5_semantic_tests() {
    test_sema_typedef_resolution();
    test_sema_struct_members();
    test_sema_enum_values();
    test_sema_function_and_call_binding();
    test_sema_scope_shadowing();
    test_sema_unresolved_is_reported();
    test_sema_unknown_type_unresolved();
    test_sema_typedef_struct_member_chain();
    test_corpus_semantic_coverage();
}
