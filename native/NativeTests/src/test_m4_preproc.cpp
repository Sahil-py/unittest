//==============================================================================
// M4 preprocessor tests - macro expansion, conditionals, includes - plus a live sweep of
// the SAS_ECU corpus measuring include-resolution and token throughput (progress table).
//==============================================================================

#include "core/diagnostic.h"
#include "frontend/preprocessor.h"
#include "frontend/source_manager.h"
#include "frontend/source_mapper.h"
#include "profile/tasking_profile.h"

#include "test_harness.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <unordered_set>
#include <vector>

using namespace cdi::core;
using namespace cdi::frontend;
using cdi::profile::TASKINGProfile;

namespace {

// Preprocess a single in-memory source; return non-trivia tokens' concatenated spelling.
std::string pp_text(std::string_view src, TASKINGProfile* profile = nullptr,
                    DiagnosticSink* sink = nullptr) {
    SourceManager sm;
    FileId f = sm.add_virtual_file("test.c", std::string(src));
    DiagnosticSink local;
    DiagnosticSink& d = sink ? *sink : local;
    Preprocessor pp(sm, profile, d);
    if (profile) pp.seed_predefined();
    if (!pp.set_main_file(f)) return "<no-main>";
    std::string out;
    for (Token t = pp.next(); !t.is_eof(); t = pp.next()) {
        if (!out.empty()) out += ' ';
        out += std::string(t.text);
    }
    return out;
}

void test_pp_object_macro() {
    TEST("object-like macro expands, including nested");
    CHECK(pp_text("#define N 42\n#define M N\nint x = M;") == "int x = 42 ;");
}

void test_pp_function_macro() {
    TEST("function-like macro with arguments");
    CHECK(pp_text("#define ADD(a,b) ((a)+(b))\nADD(1,2)") == "( ( 1 ) + ( 2 ) )");
}

void test_pp_stringize_and_paste() {
    TEST("# stringizes and ## pastes");
    CHECK(pp_text("#define STR(x) #x\nSTR(hi there)") == "\"hi there\"");
    CHECK(pp_text("#define CAT(a,b) a##b\nCAT(foo,bar)") == "foobar");
}

void test_pp_recursion_guard() {
    TEST("self-referential macro does not loop (blue paint)");
    CHECK(pp_text("#define A A\nA") == "A");
    CHECK(pp_text("#define X (X+1)\nX") == "( X + 1 )");
}

void test_pp_conditionals() {
    TEST("#if/#elif/#else/#endif select the right branch");
    CHECK(pp_text("#if 1\nyes\n#else\nno\n#endif") == "yes");
    CHECK(pp_text("#if 0\nno\n#elif 1\nmid\n#else\nx\n#endif") == "mid");
    CHECK(pp_text("#define V 5\n#if V > 3\nbig\n#endif") == "big");
}

void test_pp_defined() {
    TEST("defined operator in #if");
    CHECK(pp_text("#define P\n#if defined(P) && !defined(Q)\nok\n#endif") == "ok");
    CHECK(pp_text("#ifdef NOPE\nx\n#else\ny\n#endif") == "y");
}

void test_pp_predefined_tasking() {
    TEST("profile predefined macros are seeded (__TASKING__ selects the TASKING branch)");
    TASKINGProfile p;
    CHECK(pp_text("#if defined(__TASKING__)\ntasking\n#else\nother\n#endif", &p) == "tasking");
    CHECK(pp_text("__CTC__", &p) == "1");
}

void test_pp_builtin_line_file() {
    TEST("__LINE__ and __FILE__ expand dynamically");
    // __LINE__ on line 2 of the buffer.
    CHECK(pp_text("\n__LINE__") == "2");
    auto s = pp_text("__FILE__");
    CHECK(s.find("test.c") != std::string::npos);
}

void test_pp_include_guard() {
    TEST("#include resolves, and an include guard prevents double definition");
    namespace fs = std::filesystem;
    SourceManager sm;
    // Build two virtual files is not enough - include needs real files. Use a temp dir.
    fs::path dir = fs::temp_directory_path() / "cdi_pp_test";
    fs::create_directories(dir);
    {
        std::FILE* h = std::fopen((dir / "guard.h").string().c_str(), "wb");
        REQUIRE(h != nullptr);
        const char* body = "#ifndef GUARD_H\n#define GUARD_H\nint g = 7;\n#endif\n";
        std::fwrite(body, 1, std::strlen(body), h);
        std::fclose(h);
        std::FILE* c = std::fopen((dir / "main.c").string().c_str(), "wb");
        REQUIRE(c != nullptr);
        const char* m = "#include \"guard.h\"\n#include \"guard.h\"\nint m = g;\n";
        std::fwrite(m, 1, std::strlen(m), c);
        std::fclose(c);
    }
    DiagnosticSink d;
    Preprocessor pp(sm, nullptr, d);
    auto id = sm.load_file((dir / "main.c").string());
    REQUIRE(static_cast<bool>(id));
    REQUIRE(pp.set_main_file(id.value()));
    std::string out;
    for (Token t = pp.next(); !t.is_eof(); t = pp.next()) { if (!out.empty()) out += ' '; out += std::string(t.text); }
    // Guarded body appears exactly once; the second include is a no-op.
    CHECK(out == "int g = 7 ; int m = g ;");
    CHECK(pp.stats().includes_resolved == 2);
    CHECK(pp.stats().includes_unresolved == 0);
}

//------------------------------------------------------------------------------
// Live corpus sweep: preprocess each TU with auto-discovered include dirs, report coverage.
//------------------------------------------------------------------------------
const char* corpus_root() {
    if (const char* e = std::getenv("CDI_SAS_ECU")) return e;
    return "C:/Users/sahil/Documents/Codex/SAS_ECU-PV1_BOARDV6_V61_WithSecurity (1)";
}

void test_corpus_preprocess_coverage() {
    TEST("SAS_ECU corpus: preprocess TUs, measure include resolution + token throughput");
    namespace fs = std::filesystem;
    CDI_SKIP_UNLESS_CORPUS();
    const std::string root = corpus_root();
    std::error_code ec;
    if (!fs::exists(root, ec)) { std::printf("  [corpus not found; SKIP]\n"); CHECK(true); return; }

    // Discover include roots: every directory that contains at least one .h file.
    std::vector<std::string> inc_dirs;
    std::unordered_set<std::string> seen;
    std::vector<std::string> tus;   // .c translation units
    for (auto it = fs::recursive_directory_iterator(root, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        if (!it->is_regular_file(ec)) continue;
        const auto ext = it->path().extension().string();
        if (ext == ".h") {
            // Add the directory holding the header AND up to two ancestors, so both plain
            // (`"foo.h"`) and path-qualified (`"If/SpiIf.h"`, `<Tricore/Compilers/...>`)
            // includes resolve - a closer approximation of the project's real -I set.
            fs::path dir = it->path().parent_path();
            for (int up = 0; up < 3 && !dir.empty(); ++up) {
                std::string s = dir.string();
                if (seen.insert(s).second) inc_dirs.push_back(s);
                dir = dir.parent_path();
            }
        } else if (ext == ".c") {
            tus.push_back(it->path().string());
        }
    }
    if (tus.empty()) { std::printf("  [no .c TUs found; SKIP]\n"); CHECK(true); return; }

    TASKINGProfile profile;
    std::size_t tu_ok = 0, tu_fatal = 0;
    std::uint64_t tokens = 0, inc_ok = 0, inc_bad = 0;
    std::size_t max_depth = 0;
    std::unordered_set<std::string> unresolved;

    for (const std::string& tu : tus) {
        SourceManager sm;
        DiagnosticSink d;
        Preprocessor pp(sm, &profile, d);
        for (const std::string& dir : inc_dirs) pp.add_system_dir(dir);
        pp.seed_predefined();
        pp.define_object("__CPU_TC33X__", "1");   // corpus is TC33A; a few headers gate on it

        auto id = sm.load_file(tu);
        if (!id || !pp.set_main_file(id.value())) { ++tu_fatal; continue; }

        std::size_t n = 0;
        for (Token t = pp.next(); !t.is_eof(); t = pp.next()) { if (++n > 20000000) break; }
        tokens  += pp.stats().tokens_out;
        inc_ok  += pp.stats().includes_resolved;
        inc_bad += pp.stats().includes_unresolved;
        max_depth = std::max(max_depth, pp.stats().max_include_depth);
        for (const auto& h : pp.stats().unresolved_headers) unresolved.insert(h);
        if (d.has_fatal()) ++tu_fatal; else ++tu_ok;
    }

    const double res_pct = (inc_ok + inc_bad)
        ? 100.0 * static_cast<double>(inc_ok) / static_cast<double>(inc_ok + inc_bad) : 0.0;
    std::printf("\n  ---- M4 progress: preprocessor vs SAS_ECU ----\n");
    std::printf("    translation units    : %zu (.c)\n", tus.size());
    std::printf("    reached EOF (no fatal): %zu\n", tu_ok);
    std::printf("    fatal                 : %zu\n", tu_fatal);
    std::printf("    include dirs discovered: %zu\n", inc_dirs.size());
    std::printf("    includes resolved     : %llu\n", (unsigned long long)inc_ok);
    std::printf("    includes UNresolved   : %llu\n", (unsigned long long)inc_bad);
    std::printf("    include resolution    : %.1f%%\n", res_pct);
    std::printf("    max include depth     : %zu\n", max_depth);
    std::printf("    expanded tokens out   : %llu\n", (unsigned long long)tokens);
    std::printf("    distinct unresolved   : %zu\n", unresolved.size());
    std::size_t shown = 0;
    for (const auto& h : unresolved) { if (shown++ >= 12) break; std::printf("        ? %s\n", h.c_str()); }
    std::printf("  ----------------------------------------------\n");

    CHECK(tus.size() > 0);
    CHECK(tokens > 0);
}

}  // namespace

// ADR-017 M3: the preprocessor RECOGNISES compiler linemarkers (GNU `# L "F" flags` and ISO
// `#line L "F"`), captures them for a future SourceMapper, and - crucially - does NOT change the
// token stream: linemarkers contribute zero tokens, exactly as before.
void test_pp_linemarkers() {
    TEST("ADR-017 M3: linemarkers are recognised + preserved, tokenization unchanged");
    const char* src =
        "# 1 \"orig.c\"\n"
        "int a;\n"
        "# 5 \"orig.c\" 2\n"
        "int b;\n"
        "#line 42 \"other.c\"\n"
        "int c;\n";

    SourceManager sm;
    FileId f = sm.add_virtual_file("test.c", src);
    DiagnosticSink d;
    Preprocessor pp(sm, nullptr, d);
    REQUIRE(pp.set_main_file(f));

    // Token stream: linemarkers inject NOTHING; only the three declarations survive.
    std::string out;
    for (Token t = pp.next(); !t.is_eof(); t = pp.next()) {
        if (t.kind == TokenKind::NewLine) continue;
        if (!out.empty()) out += ' ';
        out += std::string(t.text);
    }
    CHECK(out == "int a ; int b ; int c ;");

    // Recognition + preservation: three markers with correct presumed line / file / flags.
    const auto& lm = pp.line_markers();
    REQUIRE(lm.size() == 3);

    CHECK(lm[0].presumed_line == 1);   CHECK(lm[0].file == "orig.c");  CHECK(lm[0].flags == LM_None);
    CHECK(lm[1].presumed_line == 5);   CHECK(lm[1].file == "orig.c");  CHECK(lm[1].flags == LM_ReturnFile);
    CHECK(lm[2].presumed_line == 42);  CHECK(lm[2].file == "other.c"); CHECK(lm[2].flags == LM_None);

    // Physical position is a byte offset (M4 records no line numbers). The markers appear in file
    // order, so their offsets strictly increase - enough for a future SourceMapper to bracket a
    // token by offset. Exact byte values are not asserted (brittle).
    CHECK(lm[0].physical_offset < lm[1].physical_offset);
    CHECK(lm[1].physical_offset < lm[2].physical_offset);
}

// ADR-017 M4: SourceMapper turns a physical .i byte offset back into its ORIGINAL (file, line),
// using ONLY the M3 linemarker side-channel + the .i text. It never inspects tokens or the AST;
// the test drives it the way a future consumer will - by handing it token byte offsets.
void test_source_mapper() {
    TEST("ADR-017 M4: SourceMapper maps .i offsets to original file:line across markers");
    const char* src =
        "# 1 \"orig.c\"\n"
        "int a;\n"
        "# 10 \"orig.c\"\n"
        "int b;\n"
        "#line 42 \"other.c\"\n"
        "int c;\n";

    SourceManager sm;
    FileId f = sm.add_virtual_file("unit.i", src);
    DiagnosticSink d;
    Preprocessor pp(sm, nullptr, d);
    REQUIRE(pp.set_main_file(f));

    // Collect the byte offset of each declared identifier a/b/c from the real token stream.
    std::uint32_t off_a = 0, off_b = 0, off_c = 0;
    for (Token t = pp.next(); !t.is_eof(); t = pp.next()) {
        if (t.kind != TokenKind::Identifier) continue;
        if (t.text == "a") off_a = t.span.byte_start;
        else if (t.text == "b") off_b = t.span.byte_start;
        else if (t.text == "c") off_c = t.span.byte_start;
    }
    REQUIRE(off_a && off_b && off_c);

    SourceMapper mapper(sm, f, pp.line_markers());
    REQUIRE(mapper.marker_count() == 3);

    const OriginalLocation la = mapper.map(off_a);
    CHECK(la.known()); CHECK(la.file == "orig.c");  CHECK(la.line == 1);

    const OriginalLocation lb = mapper.map(off_b);
    CHECK(lb.known()); CHECK(lb.file == "orig.c");  CHECK(lb.line == 10);

    const OriginalLocation lc = mapper.map(off_c);
    CHECK(lc.known()); CHECK(lc.file == "other.c"); CHECK(lc.line == 42);

    // An offset before any marker has no honest mapping.
    CHECK(!mapper.map(0).known());
}

void run_m4_preproc_tests() {
    test_pp_linemarkers();
    test_source_mapper();
    test_pp_object_macro();
    test_pp_function_macro();
    test_pp_stringize_and_paste();
    test_pp_recursion_guard();
    test_pp_conditionals();
    test_pp_defined();
    test_pp_predefined_tasking();
    test_pp_builtin_line_file();
    test_pp_include_guard();
    test_corpus_preprocess_coverage();
}
