//==============================================================================
// Wave B M5 - RICH SMARTSTUBS (ADR-030). Strictly ADDITIVE runtime capability, GATED by
// TestProject.rich_stubs_enabled. BYTE-IDENTITY GATE: with rich disabled, the rendered harness is
// identical regardless of rich config. Rich behaviour (sequences / arg rules / bounds / order) is proven
// end-to-end via real compilation+execution. No new execution model; generate_runtime_header untouched.
//==============================================================================

#include "testmodel/renderer.h"
#include "testmodel/serialization.h"
#include "testmodel/test_case.h"
#include "testmodel/host_backend.h"

#include "generation/harness_generator.h"
#include "profile/tasking_profile.h"
#include "semantic/semantic_model.h"
#include "analysis/program_model.h"

#include "test_harness.h"

#include <string>
#include <vector>

namespace {

using namespace cdi::testmodel;

// A minimal hand-built project: one CUT, one stub "dep", one test.
TestProject base_project() {
    TestProject p; p.source_unit = "u.c";
    CutInfo cut; cut.name = "cut"; cut.return_type_text = "int"; cut.returns_scalar = true;
    cut.source = "int cut(void){ return 0; }";
    p.cuts.push_back(cut);
    StubSig ss; ss.name = "dep"; ss.return_type_text = "int"; ss.returns_scalar = true;
    p.stub_sigs.push_back(ss);
    TestCase tc; tc.name = "t0"; tc.cut = "cut";
    StubConfig sc; sc.name = "dep"; tc.stubs.push_back(sc);
    p.cases.push_back(tc);
    return p;
}

// Compile + run a hand-built project through the real host backend.
ExecutionResult run_project(const TestProject& p) {
    cdi::semantic::SemanticModel sema; cdi::analysis::ProgramModel prog; cdi::profile::TASKINGProfile profile;
    cdi::generation::HarnessGenerator hg(sema, prog, &profile);
    const std::string compat = hg.generate_compat_header();
    const std::string runtime = hg.generate_runtime_header();
    const std::string harness = render_suite(p, compat, runtime);
    return HostMsvcBackend().run(harness);
}

// ---------------------------- BYTE-IDENTITY GATE ----------------------------

void test_m5_byte_identical_when_disabled() {
    TEST("M5 [byte-identity gate]: rich disabled renders identically WITH or WITHOUT rich config");
    const std::string compat = "/*compat*/", runtime = "/*runtime*/";

    TestProject plain = base_project();                    // no rich fields, disabled
    const std::string h_plain = render_suite(plain, compat, runtime);

    TestProject withcfg = base_project();                  // rich fields present, but STILL disabled
    withcfg.cases[0].stubs[0].return_sequence = {1, 2, 3};
    withcfg.cases[0].stubs[0].arg_rules = { {0, 5, 99} };
    withcfg.cases[0].stubs[0].has_max_calls = true; withcfg.cases[0].stubs[0].max_calls = 7;
    withcfg.cases[0].expected_call_order = {"dep"};
    const std::string h_withcfg = render_suite(withcfg, compat, runtime);

    CHECK(h_plain == h_withcfg);                           // rich config IGNORED when disabled -> byte-identical
    CHECK(h_plain.find("cdi_rich") == std::string::npos);  // no rich runtime leaks in

    TestProject enabled = base_project(); enabled.rich_stubs_enabled = true;
    const std::string h_rich = render_suite(enabled, compat, runtime);
    CHECK(h_rich != h_plain);                              // enabling the gate changes the harness
    CHECK(h_rich.find("cdi_rich_eval") != std::string::npos);
    CHECK(h_rich.find("cdi_order_record") != std::string::npos);
}

// ---------------------------- serialization ---------------------------------

void test_m5_serialization_roundtrip() {
    TEST("M5: rich StubConfig + expected_call_order + rich_stubs_enabled round-trip through JSON");
    TestProject p = base_project(); p.rich_stubs_enabled = true;
    p.cases[0].stubs[0].return_sequence = {10, 20};
    p.cases[0].stubs[0].arg_rules = { {0, 5, 99} };
    p.cases[0].stubs[0].has_min_calls = true; p.cases[0].stubs[0].min_calls = 1;
    p.cases[0].expected_call_order = {"dep"};

    const std::string json = serialize(p);
    TestProject q; std::string err;
    REQUIRE(deserialize(json, q, err));
    CHECK(q.rich_stubs_enabled);
    REQUIRE(q.cases.size() == 1u); REQUIRE(q.cases[0].stubs.size() == 1u);
    CHECK((q.cases[0].stubs[0].return_sequence == std::vector<long long>{10, 20}));
    REQUIRE(q.cases[0].stubs[0].arg_rules.size() == 1u);
    CHECK(q.cases[0].stubs[0].arg_rules[0].arg_value == 5);
    CHECK(q.cases[0].stubs[0].arg_rules[0].return_value == 99);
    CHECK(q.cases[0].stubs[0].has_min_calls);
    CHECK(q.cases[0].stubs[0].min_calls == 1);
    CHECK((q.cases[0].expected_call_order == std::vector<std::string>{"dep"}));
}

void test_m5_serialization_identical_without_rich() {
    TEST("M5: a project with NO rich fields serialises without any rich keys (byte-safe)");
    const std::string json = serialize(base_project());
    CHECK(json.find("return_sequence") == std::string::npos);
    CHECK(json.find("arg_rules") == std::string::npos);
    CHECK(json.find("rich_stubs_enabled") == std::string::npos);
    CHECK(json.find("expected_call_order") == std::string::npos);
}

void test_m5_schema_migration_old_doc() {
    TEST("M5: an older document (no rich keys) loads with defaults (forward/backward compatible)");
    const std::string old_json =
        "{\"schema_version\":2,\"name\":\"x\",\"source_unit\":\"u.c\",\"cuts\":[],\"stub_sigs\":[],"
        "\"cases\":[{\"name\":\"t\",\"cut\":\"c\",\"stubs\":[{\"name\":\"dep\",\"configure_return\":true,\"return_value\":5}]}]}";
    TestProject q; std::string err;
    REQUIRE(deserialize(old_json, q, err));
    CHECK(!q.rich_stubs_enabled);
    REQUIRE(q.cases.size() == 1u); REQUIRE(q.cases[0].stubs.size() == 1u);
    CHECK(q.cases[0].stubs[0].configure_return);           // existing field preserved
    CHECK(q.cases[0].stubs[0].return_value == 5);
    CHECK(q.cases[0].stubs[0].return_sequence.empty());    // new fields defaulted
    CHECK(!q.cases[0].stubs[0].has_max_calls);
}

// ---------------------------- rich behaviour (integration) ------------------

void test_m5_return_sequence() {
    TEST("M5 [integration]: a return SEQUENCE makes successive stub calls return distinct values");
    if (!HostMsvcBackend().available()) { std::printf("  [no host cl.exe; SKIP]\n"); CHECK(true); return; }
    TestProject p; p.source_unit = "rich.c"; p.rich_stubs_enabled = true;
    CutInfo cut; cut.name = "sum3"; cut.return_type_text = "int"; cut.returns_scalar = true;
    cut.source = "extern int ext(void);\nint sum3(void){ return ext() + ext() + ext(); }\n";
    p.cuts.push_back(cut);
    StubSig ss; ss.name = "ext"; ss.return_type_text = "int"; ss.returns_scalar = true; p.stub_sigs.push_back(ss);
    TestCase tc; tc.name = "cdi_seq"; tc.cut = "sum3";
    StubConfig sc; sc.name = "ext"; sc.return_sequence = {10, 20, 30}; tc.stubs.push_back(sc);
    tc.oracle.has_expected_return = true; tc.oracle.expected_return = 60;   // 10+20+30
    p.cases.push_back(tc);

    ExecutionResult r = run_project(p);
    if (!r.compiled) std::printf("  compile log:\n%s\n", r.compile_log.c_str());
    REQUIRE(r.compiled);
    CHECK(r.total_tests == 1);
    CHECK(r.passed_tests == 1);   // sum3 == 60 only if the sequence returned 10,20,30
}

void test_m5_argument_rule() {
    TEST("M5 [integration]: a stub returns by ARGUMENT (arg==value => return)");
    if (!HostMsvcBackend().available()) { std::printf("  [no host cl.exe; SKIP]\n"); CHECK(true); return; }
    TestProject p; p.source_unit = "rich.c"; p.rich_stubs_enabled = true;
    CutInfo cut; cut.name = "f"; cut.return_type_text = "int"; cut.returns_scalar = true;
    cut.source = "extern int g(int);\nint f(int x){ return g(x); }\n";
    cut.params.push_back(ParamSig{"x", "int", "int cdi_p0"});
    p.cuts.push_back(cut);
    StubSig ss; ss.name = "g"; ss.return_type_text = "int"; ss.returns_scalar = true;
    ss.params.push_back(ParamSig{"a", "int", "int cdi_p0"});
    p.stub_sigs.push_back(ss);
    TestCase tc; tc.name = "cdi_arg"; tc.cut = "f";
    InputValue iv; iv.kind = InputValue::Kind::Parameter; iv.target = "x"; iv.type_text = "int"; iv.value = "5";
    tc.inputs.push_back(iv);
    StubConfig sc; sc.name = "g"; sc.arg_rules = { StubConfig::ArgRule{0, 5, 99} }; tc.stubs.push_back(sc);
    tc.oracle.has_expected_return = true; tc.oracle.expected_return = 99;
    p.cases.push_back(tc);

    ExecutionResult r = run_project(p);
    if (!r.compiled) std::printf("  compile log:\n%s\n", r.compile_log.c_str());
    REQUIRE(r.compiled);
    CHECK(r.passed_tests == 1);   // g(5) -> 99 -> f == 99
}

void test_m5_max_call_bound_fails() {
    TEST("M5 [integration]: exceeding a max call bound fails the test (expectation enforced)");
    if (!HostMsvcBackend().available()) { std::printf("  [no host cl.exe; SKIP]\n"); CHECK(true); return; }
    TestProject p; p.source_unit = "rich.c"; p.rich_stubs_enabled = true;
    CutInfo cut; cut.name = "sum3"; cut.return_type_text = "int"; cut.returns_scalar = true;
    cut.source = "extern int ext(void);\nint sum3(void){ return ext() + ext() + ext(); }\n";
    p.cuts.push_back(cut);
    StubSig ss; ss.name = "ext"; ss.return_type_text = "int"; ss.returns_scalar = true; p.stub_sigs.push_back(ss);
    TestCase tc; tc.name = "cdi_bound"; tc.cut = "sum3";
    StubConfig sc; sc.name = "ext"; sc.return_sequence = {10, 20, 30};
    sc.has_max_calls = true; sc.max_calls = 2;   // ext is called 3x > 2 -> bound violated
    tc.stubs.push_back(sc);
    tc.oracle.has_expected_return = true; tc.oracle.expected_return = 60;   // return is fine; the BOUND fails
    p.cases.push_back(tc);

    ExecutionResult r = run_project(p);
    REQUIRE(r.compiled);
    CHECK(r.total_tests == 1);
    CHECK(r.passed_tests == 0);   // the max-call-bound assertion fails the test
}

void test_m5_call_order() {
    TEST("M5 [integration]: cross-stub call ORDER expectation is enforced");
    if (!HostMsvcBackend().available()) { std::printf("  [no host cl.exe; SKIP]\n"); CHECK(true); return; }
    TestProject p; p.source_unit = "rich.c"; p.rich_stubs_enabled = true;
    CutInfo cut; cut.name = "ab"; cut.return_type_text = "int"; cut.returns_scalar = true;
    cut.source = "extern int a(void);\nextern int b(void);\nint ab(void){ int x = a(); int y = b(); return x + y; }\n";
    p.cuts.push_back(cut);
    StubSig sa; sa.name = "a"; sa.return_type_text = "int"; sa.returns_scalar = true; p.stub_sigs.push_back(sa);
    StubSig sb; sb.name = "b"; sb.return_type_text = "int"; sb.returns_scalar = true; p.stub_sigs.push_back(sb);
    TestCase tc; tc.name = "cdi_order"; tc.cut = "ab";
    tc.expected_call_order = {"a", "b"};   // a() then b(): sequenced statements -> deterministic order
    p.cases.push_back(tc);

    ExecutionResult r = run_project(p);
    if (!r.compiled) std::printf("  compile log:\n%s\n", r.compile_log.c_str());
    REQUIRE(r.compiled);
    CHECK(r.passed_tests == 1);   // order a,b holds
}

}  // namespace

void run_m5_smartstubs_tests() {
    test_m5_byte_identical_when_disabled();
    test_m5_serialization_roundtrip();
    test_m5_serialization_identical_without_rich();
    test_m5_schema_migration_old_doc();
    test_m5_return_sequence();
    test_m5_argument_rule();
    test_m5_max_call_bound_fails();
    test_m5_call_order();
}
