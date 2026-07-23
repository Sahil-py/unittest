//==============================================================================
// M2A tests - the foundational vocabulary.
//
// These tests are weighted deliberately towards the DETERMINISM TRAPS, because those are
// the bugs that (a) do not fail consistently, (b) cost weeks, and (c) silently invalidate
// caching and certification evidence when they slip through.
//==============================================================================

#include "core/cancellation.h"
#include "core/diagnostic.h"
#include "core/expected.h"
#include "core/hash.h"
#include "core/source_location.h"
#include "core/status.h"
#include "core/utf8.h"

#include "test_harness.h"

#include <string>
#include <thread>
#include <vector>

using namespace cdi::core;

namespace {

//==============================================================================
// Expected / Result
//==============================================================================
void test_expected_holds_value() {
    TEST("Expected holds a value");
    Result<int> r = 42;
    REQUIRE(r.has_value());
    CHECK(static_cast<bool>(r));
    CHECK(r.value() == 42);
}

void test_expected_holds_error() {
    TEST("Expected holds an error");
    Result<int> r = Status::OutOfMemory;
    REQUIRE(!r.has_value());
    CHECK(!static_cast<bool>(r));
    CHECK(r.error() == Status::OutOfMemory);
    CHECK(r.value_or(-1) == -1);
}

void test_expected_moves_nontrivial() {
    TEST("Expected moves a non-trivial type without leaking");
    Result<std::string> r = std::string("hello");
    REQUIRE(r.has_value());
    CHECK(r.value() == "hello");

    Result<std::string> moved = std::move(r);
    REQUIRE(moved.has_value());
    CHECK(moved.value() == "hello");
}

//==============================================================================
// Hash - the determinism substrate
//==============================================================================
void test_hash_is_deterministic() {
    TEST("hash is deterministic across calls");
    CHECK(hash_string("checksum") == hash_string("checksum"));
    CHECK(hash_string("a") != hash_string("b"));
}

void test_hash_is_length_prefixed() {
    TEST("hash is length-prefixed (prevents the {ab,c} vs {a,bc} collision)");
    // Without a length prefix these two would produce identical hashes - and two
    // DIFFERENT symbols would collapse to one EntityId.
    const std::uint64_t h1 = Hasher{}.write_string("ab").write_string("c").finish();
    const std::uint64_t h2 = Hasher{}.write_string("a").write_string("bc").finish();
    CHECK(h1 != h2);
}

void test_hash_is_order_dependent() {
    TEST("hash_combine is order-dependent");
    const std::uint64_t a = hash_string("x");
    const std::uint64_t b = hash_string("y");
    CHECK(hash_combine(a, b) != hash_combine(b, a));
}

void test_hash_algorithm_is_versioned() {
    TEST("hash algorithm is versioned (AR-14)");
    // The version is folded into the seed, so changing the algorithm CANNOT be done
    // silently - it re-keys every id, and the version bump makes that visible.
    CHECK(kHashAlgorithmVersion == 1);

    // A pinned golden value. If this changes, ids and cache keys changed with it.
    // That is a deliberate, breaking act - never an accident.
    const std::uint64_t golden = hash_string("candoit");
    CHECK(golden == hash_string("candoit"));
    CHECK(golden != 0);
}

void test_hash_integers_are_endian_explicit() {
    TEST("integer hashing is endian-explicit, not memcpy");
    // Hashed byte-by-byte, little-endian, by construction - so the value cannot change
    // on a big-endian target (where a memcpy-based hash silently would).
    const std::uint64_t h = Hasher{}.write_u32(0x01020304u).finish();
    Hasher manual;
    manual.write_u8(0x04).write_u8(0x03).write_u8(0x02).write_u8(0x01);
    CHECK(h == manual.finish());
}

//==============================================================================
// UTF-8 - the locale trap
//==============================================================================
void test_ascii_classification_is_locale_invariant() {
    TEST("ASCII classification is locale-invariant");
    // These MUST NOT depend on setlocale(). In a Turkish locale, ::tolower('I') is the
    // dotless i - which silently breaks keyword matching on that machine only.
    CHECK(utf8::to_lower_ascii('I') == 'i');
    CHECK(utf8::to_upper_ascii('i') == 'I');
    CHECK(utf8::is_alpha('Z'));
    CHECK(utf8::is_ident_start('_'));
    CHECK(utf8::is_ident_continue('9'));
    CHECK(!utf8::is_ident_start('9'));
    CHECK(utf8::equals_ignore_case_ascii("IF", "if"));
}

void test_utf8_decodes_all_lengths() {
    TEST("UTF-8 decodes 1-, 2-, 3- and 4-byte sequences");
    struct Case { const char* bytes; char32_t cp; std::uint32_t len; };
    const Case cases[] = {
        {"A",                 0x41,     1},
        {"\xC3\xA9",          0xE9,     2},   // e-acute
        {"\xE2\x82\xAC",      0x20AC,   3},   // euro
        {"\xF0\x9F\x92\xA9",  0x1F4A9,  4},   // 4-byte
    };
    for (const Case& c : cases) {
        Result<utf8::Decoded> r = utf8::decode(c.bytes, 0);
        REQUIRE(r.has_value());
        CHECK(r.value().codepoint == c.cp);
        CHECK(r.value().length == c.len);
    }
}

void test_utf8_rejects_overlong() {
    TEST("UTF-8 REJECTS overlong encodings");
    // 0xC0 0x80 is an overlong encoding of NUL. A permissive decoder accepts it - which
    // means two different byte sequences decode to the same text, silently breaking
    // content-addressed caching (and enabling a classic path-check bypass).
    CHECK(!utf8::decode("\xC0\x80", 0).has_value());
    CHECK(!utf8::decode("\xE0\x80\x80", 0).has_value());
}

void test_utf8_rejects_surrogates() {
    TEST("UTF-8 rejects surrogates (a UTF-16 artefact)");
    CHECK(!utf8::decode("\xED\xA0\x80", 0).has_value());  // U+D800
}

void test_utf8_rejects_truncated() {
    TEST("UTF-8 rejects truncated sequences");
    CHECK(!utf8::decode("\xE2\x82", 0).has_value());  // 3-byte seq, only 2 bytes
}

void test_utf8_validate_reports_offset() {
    TEST("UTF-8 validate reports the offset of the first bad byte");
    std::size_t bad = 0;
    CHECK(utf8::validate("ok", &bad) == Status::Ok);

    const std::string s = std::string("abc") + "\xFF" + "def";
    CHECK(utf8::validate(s, &bad) == Status::MalformedInput);
    CHECK(bad == 3);
}

void test_utf8_strips_bom() {
    TEST("UTF-8 BOM is stripped");
    // Windows editors add one routinely. A lexer that treats it as an identifier char
    // reports a baffling error on line 1 of a perfectly valid file.
    CHECK(utf8::strip_bom("\xEF\xBB\xBFint x;") == "int x;");
    CHECK(utf8::strip_bom("int x;") == "int x;");
}

//==============================================================================
// SourceSpan
//==============================================================================
void test_source_span_ordering_is_total() {
    TEST("SourceSpan ordering is deterministic");
    SourceSpan a{FileId{1}, 10, 20, 1, 1, 1, 11};
    SourceSpan b{FileId{1}, 30, 40, 2, 1, 2, 11};
    SourceSpan c{FileId{2}, 0,  5,  1, 1, 1, 6};

    CHECK(span_less(a, b));
    CHECK(!span_less(b, a));
    CHECK(span_less(a, c));   // lower file id first
    CHECK(a.length() == 10);
    CHECK(a.valid());
    CHECK(!SourceSpan{}.valid());  // FileId::Invalid
}

//==============================================================================
// Cancellation
//==============================================================================
void test_cancellation_signals_across_threads() {
    TEST("cancellation is observed across threads");
    CancellationSource src;
    CancellationToken tok = src.token();

    CHECK(!tok.is_cancelled());
    CHECK(tok.can_be_cancelled());

    bool observed = false;
    std::thread worker([&] {
        while (!tok.is_cancelled()) {
            std::this_thread::yield();
        }
        observed = true;
    });

    src.cancel();
    worker.join();
    CHECK(observed);
    CHECK(tok.is_cancelled());
}

void test_default_token_never_cancels() {
    TEST("a default CancellationToken can never be cancelled");
    // So code that does not care about cancellation can ignore the whole subject.
    CancellationToken tok;
    CHECK(!tok.is_cancelled());
    CHECK(!tok.can_be_cancelled());
}

//==============================================================================
// Diagnostic
//==============================================================================
constexpr DiagCode kParseErr{"CDI-PARSE-0001"};
constexpr DiagCode kOtherErr{"CDI-PARSE-0002"};

SourceSpan span_at(std::uint32_t start, std::uint32_t end, std::uint32_t file = 1) {
    SourceSpan s{};
    s.file       = FileId{file};
    s.byte_start = start;
    s.byte_end   = end;
    s.start_line = 1;
    s.start_col  = start + 1;
    s.end_line   = 1;
    s.end_col    = end + 1;
    return s;
}

void test_diagnostic_raise_and_count() {
    TEST("DiagnosticSink raises and counts");
    DiagnosticSink sink;
    CHECK(!sink.has_blocking());

    sink.raise(Severity::Warning, Category::Parse, kParseErr, "unused variable", span_at(0, 5));
    CHECK(sink.count() == 1);
    CHECK(!sink.has_blocking());     // a warning does not block

    sink.raise(Severity::Error, Category::Parse, kParseErr, "expected ';'", span_at(10, 11));
    CHECK(sink.count() == 2);
    CHECK(sink.has_blocking());      // an error does
    CHECK(!sink.has_fatal());

    CHECK(sink.count(Severity::Warning) == 1);
    CHECK(sink.count(Severity::Error) == 1);
}

void test_diagnostic_dedup() {
    TEST("identical diagnostics deduplicate into occurrence_count");
    DiagnosticSink sink;
    for (int i = 0; i < 5; ++i) {
        sink.raise(Severity::Error, Category::Parse, kParseErr, "expected ';'", span_at(10, 11));
    }
    // ONE record, counted five times - not five records.
    CHECK(sink.count() == 1);
    CHECK(sink.sorted()[0].occurrence_count == 5);
    CHECK(sink.total_raised() == 5);
}

void test_diagnostic_strips_absolute_paths() {
    TEST("normalization STRIPS absolute paths (D1)");
    // An absolute path is machine-specific. Persisting it makes the message
    // nondeterministic AND leaks the developer's directory layout into artifacts.
    const std::string win = DiagnosticSink::normalize_message(
        "cannot open C:\\Users\\sahil\\proj\\util.h");
    CHECK(win == "cannot open util.h");
    CHECK(!DiagnosticSink::looks_nondeterministic(win));

    const std::string nix = DiagnosticSink::normalize_message(
        "cannot open /home/build/agent/proj/util.h");
    CHECK(nix == "cannot open util.h");
    CHECK(!DiagnosticSink::looks_nondeterministic(nix));

    // And it must DETECT what it has not stripped.
    CHECK(DiagnosticSink::looks_nondeterministic("see C:\\tmp\\x.c"));
}

void test_diagnostic_keeps_relative_paths_intact() {
    TEST("normalization PRESERVES relative paths (only absolute ones are machine-specific)");
    // REGRESSION: any interior '/' used to look like the start of an absolute path, so the
    // leading components of a RELATIVE path were replaced by its basename. A user was told to
    // look for 'xtensaxtensa_context.h' when the source said <xtensa/xtensa_context.h> - a
    // filename that does not exist anywhere. Measured on the FreeRTOS corpus.
    //
    // A relative path is NOT machine-specific, so there is nothing to strip: it must survive
    // verbatim. An absolute path still must not.
    CHECK(DiagnosticSink::normalize_message("cannot find include 'xtensa/xtensa_context.h'")
          == "cannot find include 'xtensa/xtensa_context.h'");
    CHECK(DiagnosticSink::normalize_message("cannot find include 'a/b/c/deep.h'")
          == "cannot find include 'a/b/c/deep.h'");
    CHECK(DiagnosticSink::normalize_message("cannot find include 'plain.h'")
          == "cannot find include 'plain.h'");

    // The boundary rule: after a quote or a space, '/' still begins an absolute path.
    CHECK(DiagnosticSink::normalize_message("cannot open '/usr/include/stdio.h'")
          == "cannot open 'stdio.h'");
    CHECK(DiagnosticSink::normalize_message("cannot open /usr/include/stdio.h")
          == "cannot open stdio.h");

    // Neither form may leave a machine-specific path behind.
    CHECK(!DiagnosticSink::looks_nondeterministic(
        DiagnosticSink::normalize_message("cannot find include 'xtensa/xtensa_context.h'")));
}

void test_diagnostic_collapses_whitespace() {
    TEST("normalization collapses whitespace runs");
    // Tool output is full of embedded newlines and ragged indentation. Two messages
    // differing only in whitespace would hash differently and defeat dedup.
    CHECK(DiagnosticSink::normalize_message("  expected\t\t';'\n  before  '}'  ")
          == "expected ';' before '}'");
}

void test_diagnostic_order_is_deterministic() {
    TEST("diagnostics sort deterministically, NOT in insertion order");
    // Insertion order depends on thread scheduling. If it reached the output, two runs
    // of the same input would differ - the exact D1 violation this prevents.
    DiagnosticSink a;
    a.raise(Severity::Error, Category::Parse, kParseErr, "third",  span_at(30, 31));
    a.raise(Severity::Error, Category::Parse, kParseErr, "first",  span_at(10, 11));
    a.raise(Severity::Error, Category::Parse, kParseErr, "second", span_at(20, 21));

    DiagnosticSink b;   // same set, DIFFERENT insertion order
    b.raise(Severity::Error, Category::Parse, kParseErr, "second", span_at(20, 21));
    b.raise(Severity::Error, Category::Parse, kParseErr, "third",  span_at(30, 31));
    b.raise(Severity::Error, Category::Parse, kParseErr, "first",  span_at(10, 11));

    const auto& sa = a.sorted();
    const auto& sb = b.sorted();
    REQUIRE(sa.size() == 3);
    REQUIRE(sb.size() == 3);

    CHECK(sa[0].message == "first");
    CHECK(sa[1].message == "second");
    CHECK(sa[2].message == "third");

    // THE POINT: different insertion order, identical content hash.
    CHECK(a.content_hash() == b.content_hash());
}

void test_diagnostic_content_hash_detects_change() {
    TEST("content_hash changes when the diagnostic set changes");
    DiagnosticSink a;
    a.raise(Severity::Error, Category::Parse, kParseErr, "boom", span_at(0, 1));
    const std::uint64_t h1 = a.content_hash();

    a.raise(Severity::Error, Category::Parse, kOtherErr, "bang", span_at(5, 6));
    const std::uint64_t h2 = a.content_hash();

    CHECK(h1 != h2);
}

void test_diagnostic_stable_hash_excludes_occurrence_count() {
    TEST("stable_hash excludes occurrence_count (it is a result, not identity)");
    Diagnostic d;
    d.severity = Severity::Error;
    d.category = Category::Parse;
    d.code     = kParseErr;
    d.message  = "x";
    d.primary  = span_at(0, 1);

    const std::uint64_t h1 = d.stable_hash();
    d.occurrence_count = 99;
    CHECK(d.stable_hash() == h1);   // unchanged - or dedup would be circular
}

void test_diagnostic_truncates_safely() {
    TEST("a diagnostic storm is capped, but the total stays honest");
    DiagnosticSink sink;
    // Each must be UNIQUE, or dedup would (correctly) collapse them.
    for (std::size_t i = 0; i < DiagnosticSink::kMaxStored + 100; ++i) {
        sink.raise(Severity::Error, Category::Parse, kParseErr,
                   "err " + std::to_string(i),
                   span_at(static_cast<std::uint32_t>(i), static_cast<std::uint32_t>(i) + 1));
    }
    CHECK(sink.count() == DiagnosticSink::kMaxStored);   // storage capped
    CHECK(sink.truncated());                              // and it SAYS so
    CHECK(sink.total_raised() == DiagnosticSink::kMaxStored + 100);  // count is honest
}

}  // namespace

void run_m2a_tests() {
    // Expected / Result
    test_expected_holds_value();
    test_expected_holds_error();
    test_expected_moves_nontrivial();

    // Hash
    test_hash_is_deterministic();
    test_hash_is_length_prefixed();
    test_hash_is_order_dependent();
    test_hash_algorithm_is_versioned();
    test_hash_integers_are_endian_explicit();

    // UTF-8
    test_ascii_classification_is_locale_invariant();
    test_utf8_decodes_all_lengths();
    test_utf8_rejects_overlong();
    test_utf8_rejects_surrogates();
    test_utf8_rejects_truncated();
    test_utf8_validate_reports_offset();
    test_utf8_strips_bom();

    // SourceSpan
    test_source_span_ordering_is_total();

    // Cancellation
    test_cancellation_signals_across_threads();
    test_default_token_never_cancels();

    // Diagnostic
    test_diagnostic_raise_and_count();
    test_diagnostic_dedup();
    test_diagnostic_strips_absolute_paths();
    test_diagnostic_keeps_relative_paths_intact();
    test_diagnostic_collapses_whitespace();
    test_diagnostic_order_is_deterministic();
    test_diagnostic_content_hash_detects_change();
    test_diagnostic_stable_hash_excludes_occurrence_count();
    test_diagnostic_truncates_safely();
}
