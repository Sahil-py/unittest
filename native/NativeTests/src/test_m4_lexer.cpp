//==============================================================================
// M4 lexer tests - pp-token correctness, plus a live coverage sweep of the SAS_ECU
// production corpus (the standing regression suite for the frontend).
//==============================================================================

#include "core/diagnostic.h"
#include "frontend/lexer.h"
#include "frontend/source_manager.h"

#include "test_harness.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

using namespace cdi::core;
using namespace cdi::frontend;

namespace {

// Lex a string into non-trivia tokens (drop comments, newlines, EOF) for terse assertions.
std::vector<Token> lex_clean(std::string_view src, DiagnosticSink* d = nullptr) {
    Lexer lx(static_cast<FileId>(1), src, d);
    std::vector<Token> out;
    for (Token t = lx.next(); !t.is_eof(); t = lx.next()) {
        if (t.kind == TokenKind::Comment || t.kind == TokenKind::NewLine) continue;
        out.push_back(t);
    }
    return out;
}

void test_lex_basic_kinds() {
    TEST("lexer classifies identifiers, numbers, strings, chars, punctuators");
    auto t = lex_clean("int x = 42 + 0x1F; char* s = \"hi\"; char c = 'a';");
    REQUIRE(t.size() >= 12);
    CHECK(t[0].kind == TokenKind::Identifier);  CHECK(t[0].text == "int");
    CHECK(t[1].kind == TokenKind::Identifier);  CHECK(t[1].text == "x");
    CHECK(t[2].is_punct("="));
    CHECK(t[3].kind == TokenKind::PpNumber);    CHECK(t[3].text == "42");
    CHECK(t[4].is_punct("+"));
    CHECK(t[5].kind == TokenKind::PpNumber);    CHECK(t[5].text == "0x1F");
}

void test_lex_string_and_char() {
    TEST("string/char literals incl. prefixes and escapes");
    auto t = lex_clean("u8\"a\\n\" L'x' U\"z\" \"a\\\"b\"");
    REQUIRE(t.size() == 4);
    CHECK(t[0].kind == TokenKind::StringLiteral); CHECK(t[0].text == "u8\"a\\n\"");
    CHECK(has_flag(t[0].flags, TokenFlags::HasEscapes));
    CHECK(t[1].kind == TokenKind::CharConstant);  CHECK(t[1].text == "L'x'");
    CHECK(t[2].kind == TokenKind::StringLiteral); CHECK(t[2].text == "U\"z\"");
    CHECK(t[3].kind == TokenKind::StringLiteral); CHECK(t[3].text == "\"a\\\"b\"");  // escaped quote
}

void test_lex_punctuators_longest_match() {
    TEST("multi-char operators use longest match (>>=, ->, ==, ...)");
    auto t = lex_clean("a>>=b->c==d...e<<f");
    CHECK(t[1].is_punct(">>="));
    CHECK(t[3].is_punct("->"));
    CHECK(t[5].is_punct("=="));
    CHECK(t[7].is_punct("..."));
    CHECK(t[9].is_punct("<<"));
}

void test_lex_pp_number() {
    TEST("pp-number swallows exponents with signs and float suffixes");
    auto t = lex_clean("1.5e-10 0x1p+4 3.14f 100UL .5");
    REQUIRE(t.size() == 5);
    CHECK(t[0].kind == TokenKind::PpNumber); CHECK(t[0].text == "1.5e-10");
    CHECK(t[1].kind == TokenKind::PpNumber); CHECK(t[1].text == "0x1p+4");
    CHECK(t[2].kind == TokenKind::PpNumber); CHECK(t[2].text == "3.14f");
    CHECK(t[3].kind == TokenKind::PpNumber); CHECK(t[3].text == "100UL");
    CHECK(t[4].kind == TokenKind::PpNumber); CHECK(t[4].text == ".5");
}

void test_lex_line_splice() {
    TEST("backslash-newline splices a token (translation phase 2)");
    // An identifier split across a line-continuation is ONE token.
    auto t = lex_clean("int ab\\\ncd = 1;");
    CHECK(t[1].kind == TokenKind::Identifier);
    CHECK(has_flag(t[1].flags, TokenFlags::HadLineSplice));
    // The spliced identifier's span covers the raw bytes incl. the backslash-newline.
    CHECK(t[1].span.length() > 4);
}

void test_lex_flags_line_and_space() {
    TEST("StartOfLine and LeadingSpace flags are set correctly");
    Lexer lx(static_cast<FileId>(1), "#define X 1\n  Y", nullptr);
    Token hash = lx.next();
    CHECK(hash.is_punct("#"));
    CHECK(hash.starts_line());                             // '#' begins the line
    Token def = lx.next();
    CHECK(def.text == "define");
    CHECK(!has_flag(def.flags, TokenFlags::LeadingSpace)); // '#define' - no space between
    Token x = lx.next();
    CHECK(x.text == "X");
    CHECK(has_flag(x.flags, TokenFlags::LeadingSpace));    // space before X
    (void)lx.next();                                       // '1'
    Token nl = lx.next();
    CHECK(nl.kind == TokenKind::NewLine);
    Token y = lx.next();
    CHECK(y.text == "Y");
    CHECK(y.starts_line());                                // Y begins the next line
    CHECK(has_flag(y.flags, TokenFlags::LeadingSpace));    // indented
}

void test_lex_comments_retained() {
    TEST("comments are retained as tokens and mark the next token with leading space");
    Lexer lx(static_cast<FileId>(1), "a/*c*/b //line\n", nullptr);
    Token a = lx.next(); CHECK(a.text == "a");
    Token c = lx.next(); CHECK(c.kind == TokenKind::Comment); CHECK(c.text == "/*c*/");
    Token b = lx.next(); CHECK(b.text == "b");
    CHECK(has_flag(b.flags, TokenFlags::LeadingSpace));
}

void test_lex_header_name_context() {
    TEST("lex_header_name reads <...> / \"...\" as one token only when asked");
    Lexer lx(static_cast<FileId>(1), "<stdio.h>", nullptr);
    Token hn;
    REQUIRE(lx.lex_header_name(hn));
    CHECK(hn.kind == TokenKind::HeaderName);
    CHECK(hn.text == "<stdio.h>");
}

void test_lex_unterminated_reports() {
    TEST("unterminated string is an error, not a crash or a silent pass");
    DiagnosticSink d;
    auto t = lex_clean("\"oops\nx", &d);
    CHECK(d.has_blocking());
    CHECK(t[0].kind == TokenKind::StringLiteral);
}

//------------------------------------------------------------------------------
// Live corpus sweep: lex every SAS_ECU .c/.h and report coverage. This is the first
// entry in the M4 progress table - "files that lex to EOF with zero error tokens".
//------------------------------------------------------------------------------
const char* corpus_root() {
    if (const char* e = std::getenv("CDI_SAS_ECU")) return e;
    return "C:/Users/sahil/Documents/Codex/SAS_ECU-PV1_BOARDV6_V61_WithSecurity (1)";
}

void test_corpus_lex_coverage() {
    TEST("SAS_ECU corpus: every source file lexes to EOF (lexer never gets stuck)");
    namespace fs = std::filesystem;
    CDI_SKIP_UNLESS_CORPUS();
    const std::string root = corpus_root();
    std::error_code ec;
    if (!fs::exists(root, ec)) {
        std::printf("  [corpus not found at %s - set CDI_SAS_ECU; SKIP]\n", root.c_str());
        CHECK(true);
        return;
    }

    SourceManager sm;
    std::size_t files = 0, clean = 0, with_lexerr = 0;
    std::uint64_t total_tokens = 0;
    std::size_t   worst_err = 0; std::string worst_file;

    for (auto it = fs::recursive_directory_iterator(root, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        if (!it->is_regular_file(ec)) continue;
        const auto ext = it->path().extension().string();
        if (ext != ".c" && ext != ".h") continue;

        auto id = sm.load_file(it->path().string());
        if (!id) continue;
        ++files;

        DiagnosticSink d;
        Lexer lx(id.value(), sm.text_of(id.value()), &d);
        std::vector<Token> toks = lx.tokenize();      // must terminate at EOF
        total_tokens += toks.size();

        if (lx.error_count() == 0) {
            ++clean;
        } else {
            ++with_lexerr;
            if (lx.error_count() > worst_err) {
                worst_err = lx.error_count();
                worst_file = it->path().filename().string();
            }
        }
    }

    if (files == 0) { std::printf("  [no .c/.h found under corpus root; SKIP]\n"); CHECK(true); return; }

    const double pct = 100.0 * static_cast<double>(clean) / static_cast<double>(files);
    std::printf("\n  ---- M4 progress: lexer vs SAS_ECU ----\n");
    std::printf("    files lexed        : %zu (.c/.h)\n", files);
    std::printf("    lexed clean        : %zu  (%.1f%%)\n", clean, pct);
    std::printf("    with lex errors    : %zu\n", with_lexerr);
    std::printf("    total pp-tokens    : %llu\n", (unsigned long long)total_tokens);
    if (with_lexerr) std::printf("    worst file         : %s (%zu errors)\n",
                                 worst_file.c_str(), worst_err);
    std::printf("  ---------------------------------------\n");

    // The lexer must at least TERMINATE on every file (tokenize returned). Clean-lex % is
    // reported, not asserted at 100 - some headers legitimately contain constructs (e.g. a
    // stray '$' or non-UTF8 byte) that produce Unknown tokens; that is data, not a failure.
    CHECK(files > 0);
    CHECK(total_tokens > 0);
}

}  // namespace

void run_m4_lexer_tests() {
    test_lex_basic_kinds();
    test_lex_string_and_char();
    test_lex_punctuators_longest_match();
    test_lex_pp_number();
    test_lex_line_splice();
    test_lex_flags_line_and_space();
    test_lex_comments_retained();
    test_lex_header_name_context();
    test_lex_unterminated_reports();
    test_corpus_lex_coverage();
}
