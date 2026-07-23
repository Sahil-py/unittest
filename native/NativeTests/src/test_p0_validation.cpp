//==============================================================================
// P0 Stage 5 - TestEnvironment validation.
// Pure model analysis into core::Diagnostics. Covers: valid environment, missing required fields,
// duplicate paths, invalid configuration, warnings, blocking errors, multiple diagnostics, and
// deterministic ordering. NO persistence/lifecycle/filesystem involvement.
//==============================================================================

#include "product/test_environment.h"
#include "product/test_environment_validation.h"

#include "test_harness.h"

#include <string>
#include <string_view>

using namespace cdi::product;
using cdi::core::DiagnosticSink;
using cdi::core::Severity;

namespace {

TestEnvironment valid_env() {
    TestEnvironment e;
    e.id   = "id-1";
    e.name = "queue";
    e.units = { Unit{"src/queue.c", "UUT"} };
    e.search_list.defines = { "UNIT_TEST=1", "configUSE_TRACE_FACILITY" };
    return e;
}

bool has_code(DiagnosticSink& sink, const char* code) {
    for (const auto& d : sink.sorted())
        if (std::string_view(d.code.value) == code) return true;
    return false;
}

void test_p0v_valid_env_only_compiler_advisory() {
    // Updated for P2 Stage A: a compiler-less environment is otherwise clean but now carries the
    // advisory CDI-CONFIG-0013 (no compiler configured -> Warning). Supersedes the P0 "no diagnostics"
    // baseline; the environment is still valid and non-blocking (0013 is advisory, not an Error).
    TEST("P2: an otherwise-valid environment carries only the 'no compiler' advisory; no errors, no block");
    DiagnosticSink sink;
    validate(valid_env(), sink);
    CHECK(!sink.has_blocking());
    CHECK(sink.count(Severity::Error) == 0);
    CHECK(has_code(sink, "CDI-CONFIG-0013"));
}

void test_p0v_missing_required_fields() {
    TEST("P0 Stage5: missing name and id are blocking Errors");
    TestEnvironment e = valid_env();
    e.name = "";
    e.id   = "";
    DiagnosticSink sink;
    validate(e, sink);
    CHECK(has_code(sink, "CDI-CONFIG-0001"));   // missing name
    CHECK(has_code(sink, "CDI-CONFIG-0002"));   // missing id
    CHECK(sink.has_blocking());
}

void test_p0v_duplicate_paths() {
    TEST("P0 Stage5: duplicate unit paths are a blocking Error (case/slash-insensitive)");
    TestEnvironment e = valid_env();
    e.units = { Unit{"src/queue.c"}, Unit{"src\\Queue.c"} };   // same after normalization on Windows
    DiagnosticSink sink;
    validate(e, sink);
    CHECK(has_code(sink, "CDI-CONFIG-0005"));
    CHECK(sink.has_blocking());
}

void test_p0v_invalid_configuration() {
    TEST("P0 Stage5: empty unit path (Error) and malformed define (Warning)");
    TestEnvironment e = valid_env();
    e.units = { Unit{""} };                 // empty path -> Error
    e.search_list.defines = { "1BAD=x" };   // invalid macro name -> Warning
    DiagnosticSink sink;
    validate(e, sink);
    CHECK(has_code(sink, "CDI-CONFIG-0004"));   // empty unit path
    CHECK(has_code(sink, "CDI-CONFIG-0006"));   // malformed define
    CHECK(sink.has_blocking());                 // the empty path blocks
}

void test_p0v_warnings_do_not_block() {
    TEST("P0 Stage5: an empty environment is a non-blocking Warning");
    TestEnvironment e;
    e.id = "i"; e.name = "n";               // valid identity, but no units
    DiagnosticSink sink;
    validate(e, sink);
    CHECK(has_code(sink, "CDI-CONFIG-0003"));           // empty environment
    CHECK(sink.count(Severity::Warning) >= 1);
    CHECK(!sink.has_blocking());                        // a Warning must not block
}

void test_p0v_role_validity() {
    // Updated for P1 Stage 1 (Functional Spec 6.1): the role set is now defined, so a VALID non-UUT
    // role is clean and only an UNKNOWN value is flagged (Warning). This supersedes P0's behaviour of
    // flagging any non-UUT role as Info. The rule reuses code CDI-CONFIG-0007.
    TEST("P1: a valid non-UUT role is clean; an unknown role is a non-blocking Warning");
    TestEnvironment e = valid_env();
    e.units = { Unit{"src/q.c", "StubbedDependent"} };   // now a valid role
    DiagnosticSink sink;
    validate(e, sink);
    CHECK(!has_code(sink, "CDI-CONFIG-0007"));
    CHECK(!sink.has_blocking());

    TestEnvironment e2 = valid_env();
    e2.units = { Unit{"src/q.c", "Bogus"} };             // unknown role value
    DiagnosticSink sink2;
    validate(e2, sink2);
    CHECK(has_code(sink2, "CDI-CONFIG-0007"));
    CHECK(sink2.count(Severity::Warning) >= 1);
    CHECK(!sink2.has_blocking());
}

void test_p0v_multiple_diagnostics() {
    TEST("P0 Stage5: multiple independent problems yield multiple diagnostics");
    TestEnvironment e;                          // empty name + empty id + no units
    e.search_list.defines = { "=bad" };         // + malformed define
    DiagnosticSink sink;
    validate(e, sink);
    CHECK(sink.count() >= 4);
    CHECK(sink.has_blocking());
}

void test_p0v_deterministic_ordering() {
    TEST("P0 Stage5: identical models produce an identical diagnostic set");
    TestEnvironment e;
    e.units = { Unit{"a.c"}, Unit{"a.c"}, Unit{""} };   // duplicate + empty-path + (empty id/name)
    DiagnosticSink s1, s2;
    validate(e, s1);
    validate(e, s2);
    CHECK(s1.content_hash() == s2.content_hash());       // deterministic
    CHECK(s1.count() == s2.count());
}

}  // namespace

void run_p0_validation_tests() {
    test_p0v_valid_env_only_compiler_advisory();
    test_p0v_missing_required_fields();
    test_p0v_duplicate_paths();
    test_p0v_invalid_configuration();
    test_p0v_warnings_do_not_block();
    test_p0v_role_validity();
    test_p0v_multiple_diagnostics();
    test_p0v_deterministic_ordering();
}
