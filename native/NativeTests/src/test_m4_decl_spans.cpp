//==============================================================================
// Declaration SPANS - a Decl's span must cover the whole declaration, not its first token.
//
// `Parser::new_decl` captures whatever token is current when the node is created, which for a
// function definition is the OPENING BRACE. Every consumer that wanted the declaration's text
// therefore received one token: the test-plan source slice was 1 byte for every function in every
// file, so the UI could not display the unit under test, and reported locations pointed at the
// brace rather than the signature.
//
// Found by comparing engine output against a hand-written ground truth for FreeRTOS timers.c
// (docs/validation/groundtruth/GT-timers.md, WI-41). The frontend was frozen; this is the measured
// corpus defect that justified reopening it, and the fix is deliberately confined to completing
// spans - no other parser behaviour is touched.
//
// Spans carry BYTE OFFSETS only. `start_line` stays 0 until SourceManager::resolve_lines derives
// it, so the line assertions here resolve explicitly rather than reading the field raw.
//==============================================================================

#include "core/arena.h"
#include "core/diagnostic.h"
#include "frontend/parser.h"
#include "frontend/preprocessor.h"
#include "frontend/source_manager.h"

#include "test_harness.h"

#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

using namespace cdi::core;
using namespace cdi::frontend;

namespace {

struct Spanned {
    SourceManager sm;
    DiagnosticSink diag;
    Arena arena;
    std::vector<Token> toks;
    Decl* tu = nullptr;
    FileId file{};
    std::string text;

    void run(std::string_view src) {
        text.assign(src);
        file = sm.add_virtual_file("t.c", text);
        Preprocessor pp(sm, nullptr, diag);
        (void)pp.set_main_file(file);
        toks = pp.run();
        Parser parser(toks, nullptr, arena, diag);
        tu = parser.parse_translation_unit();
    }

    const Decl* find(std::string_view name) const {
        for (const Decl* d : tu->children) {
            if (d == nullptr) continue;
            if (d->name == name) return d;
            for (const Decl* c : d->children)      // multi-declarator groups
                if (c && c->name == name) return c;
        }
        return nullptr;
    }

    // The exact source text the span selects - the thing a viewer would show.
    std::string slice_of(const Decl* d) const {
        if (!d || d->span.byte_end <= d->span.byte_start) return {};
        if (d->span.byte_end > text.size()) return {};
        return text.substr(d->span.byte_start, d->span.byte_end - d->span.byte_start);
    }

    unsigned start_line_of(const Decl* d) const {
        SourceSpan s = d->span;
        sm.resolve_lines(s);
        return s.start_line;
    }
};

bool contains(const std::string& h, std::string_view n) { return h.find(n) != std::string::npos; }

// ---------------------------------------------------------------------------
void test_single_line_definition() {
    TEST("decl span: a single-line function definition spans signature through closing brace");
    Spanned p; p.run("int add(int a, int b){ return a + b; }\n");

    const Decl* fn = p.find("add"); REQUIRE(fn != nullptr);
    const std::string s = p.slice_of(fn);
    std::printf("  slice = %s\n", s.c_str());

    CHECK(contains(s, "int add"));        // starts at the specifiers, not at '{'
    CHECK(contains(s, "return a + b"));   // includes the body
    CHECK(!s.empty() && s.back() == '}'); // ends at the closing brace
}

void test_multi_line_signature() {
    TEST("decl span: a signature spread over several lines starts at the first specifier");
    Spanned p; p.run(
        "\n"
        "long compute(int alpha,\n"
        "             int beta,\n"
        "             int gamma)\n"
        "{\n"
        "    return alpha + beta + gamma;\n"
        "}\n");

    const Decl* fn = p.find("compute"); REQUIRE(fn != nullptr);
    const std::string s = p.slice_of(fn);

    CHECK(contains(s, "long compute"));
    CHECK(contains(s, "int gamma"));                 // the whole parameter list
    CHECK(contains(s, "alpha + beta + gamma"));      // the body
    CHECK(!s.empty() && s.back() == '}');

    // The anchor is the SIGNATURE line (2), not the brace line (5). That distinction is the
    // difference between "jump to the function" and "jump to somewhere inside it".
    CHECK(p.start_line_of(fn) == 2);
}

void test_prototype() {
    TEST("decl span: a prototype spans through its semicolon and excludes what follows");
    Spanned p; p.run(
        "int declared_only(int x);\n"
        "int other(void){ return 0; }\n");

    const Decl* proto = p.find("declared_only"); REQUIRE(proto != nullptr);
    const std::string s = p.slice_of(proto);
    std::printf("  slice = %s\n", s.c_str());

    CHECK(contains(s, "int declared_only(int x)"));
    CHECK(!s.empty() && s.back() == ';');
    CHECK(!contains(s, "other"));        // must not run into the next declaration
}

void test_definition_and_prototype_of_same_function_differ() {
    TEST("decl span: a prototype and its definition select different text");
    Spanned p; p.run(
        "int f(int x);\n"
        "int f(int x){ return x * 2; }\n");

    // Both declarations exist; whichever the model keeps, its slice must be a real, bounded range.
    const Decl* d = p.find("f"); REQUIRE(d != nullptr);
    const std::string s = p.slice_of(d);
    CHECK(!s.empty());
    CHECK(contains(s, "int f(int x)"));
    // Never the whole file: a span that swallowed both declarations would also be "non-empty".
    CHECK(s.size() < p.text.size());
}

void test_byte_range_is_exact() {
    TEST("decl span: byte_start/byte_end are exact offsets into the source buffer");
    const std::string src = "/*x*/int marker(void){ return 7; }\n";
    Spanned p; p.run(src);

    const Decl* fn = p.find("marker"); REQUIRE(fn != nullptr);
    REQUIRE(fn->span.byte_end > fn->span.byte_start);
    CHECK(fn->span.byte_end <= src.size());

    // The offsets must index the ORIGINAL buffer, not a copy or a re-lex - so the text at
    // byte_start is where the declaration really begins.
    CHECK(src.compare(fn->span.byte_start, 3, "int") == 0);
    CHECK(src[fn->span.byte_end - 1] == '}');
}

void test_source_line_mapping() {
    TEST("decl span: line mapping resolves to the declaration's own line");
    Spanned p; p.run(
        "int first(void){ return 1; }\n"      // line 1
        "\n"
        "\n"
        "int fourth(void){ return 4; }\n");   // line 4

    const Decl* a = p.find("first");  REQUIRE(a != nullptr);
    const Decl* b = p.find("fourth"); REQUIRE(b != nullptr);

    CHECK(p.start_line_of(a) == 1);
    CHECK(p.start_line_of(b) == 4);

    // Raw spans carry byte offsets only; resolve_lines is what derives the number. Reading the
    // field without resolving is what made every test plan report line 0.
    CHECK(a->span.start_line == 0);
}

void test_multi_declarator_line() {
    TEST("decl span: every declarator on a shared line gets the whole declaration");
    Spanned p; p.run("int alpha = 1, beta = 2;\n");

    const Decl* a = p.find("alpha"); REQUIRE(a != nullptr);
    const Decl* b = p.find("beta");  REQUIRE(b != nullptr);

    // Both share the specifiers, so both carry the full statement. Splitting it would give `beta`
    // a range with no type in it.
    CHECK(contains(p.slice_of(a), "int alpha = 1, beta = 2;"));
    CHECK(contains(p.slice_of(b), "int alpha = 1, beta = 2;"));
}

}  // namespace

void run_m4_decl_span_tests() {
    test_single_line_definition();
    test_multi_line_signature();
    test_prototype();
    test_definition_and_prototype_of_same_function_differ();
    test_byte_range_is_exact();
    test_source_line_mapping();
    test_multi_declarator_line();
}
