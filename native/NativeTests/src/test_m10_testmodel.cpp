//==============================================================================
// M10 Test-Case model tests - canonical model, versioned JSON persistence + migration, the
// IExecutionBackend seam, and end-to-end proof that generated C is a RENDERING of a (reloaded)
// TestCase model.
//==============================================================================

#include "analysis/program_analyzer.h"
#include "core/arena.h"
#include "core/diagnostic.h"
#include "frontend/parser.h"
#include "frontend/preprocessor.h"
#include "frontend/source_manager.h"
#include "generation/harness_generator.h"
#include "testmodel/identity.h"
#include "testmodel/oracle_engine.h"
#include "testmodel/authoring.h"
#include "testmodel/preservation.h"
#include "profile/tasking_profile.h"
#include "semantic/analyzer.h"
#include "strategy/strategy_engine.h"
#include "testmodel/builder.h"
#include "testmodel/host_backend.h"
#include "testmodel/renderer.h"
#include "testmodel/serialization.h"

#include "test_harness.h"

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

using namespace cdi::core;
using namespace cdi::frontend;
using namespace cdi::semantic;
using namespace cdi::analysis;
using namespace cdi::strategy;
using namespace cdi::testmodel;
using cdi::profile::TASKINGProfile;

namespace {

bool contains(const std::string& h, const std::string& n) { return h.find(n) != std::string::npos; }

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
    FunctionInfo* fn(std::string_view n){ for(auto&f:prog.functions) if(f.sym&&f.sym->name==n) return &f; return nullptr; }
    TestProject build(std::string_view name, std::string_view src) {
        StrategyEngine eng(sema, prog); StrategyStats st{};
        TestPlan plan = eng.analyze(*fn(name), st);
        TestProjectBuilder b(sema, prog, &profile);
        return b.build(*fn(name), plan, src);
    }
};

void test_model_built_from_pipeline() {
    TEST("builder produces a canonical TestProject with cases, signatures, oracle");
    const char* src = "int limit(int speed){ if (speed > 100) return 1; return 0; }";
    Pipe p; p.run(src);
    TestProject proj = p.build("limit", src);
    CHECK(!proj.cases.empty());
    CHECK(proj.cuts.size() == 1);
    CHECK(proj.cuts[0].name == "limit");
    CHECK(proj.cuts[0].params.size() == 1);
    CHECK(proj.schema_version == kCurrentSchemaVersion);
    // Oracle classification is carried on each case.
    for (auto& c : proj.cases) CHECK(c.oracle.classification != OracleSpec::Class::Unknown ||
                                     !c.oracle.reason.empty());
}

// F3 (found on the Beacon corpus): a TYPEDEF'd return type must be seen through, so its value is
// captured for the automatic oracle. Before the fix, `is_scalar` hit `default: return false` on any
// typedef, so `bcn_status`/`uint32_t`/`TickType_t` and enum returns all rendered `ret=aggregate` and
// the automatic return-value oracle was silently disabled for essentially all embedded code.
void test_typedef_and_enum_returns_are_captured_not_aggregate() {
    TEST("F3: typedef'd and enum return types are scalar-captured, not treated as aggregate");

    const char* src =
        "typedef int i32_t;\n"
        "typedef enum { R_OK = 0, R_ERR = 1 } status_t;\n"
        "i32_t   f_typedef_int(i32_t a){ return a + 1; }\n"
        "status_t f_enum(int a){ if (a > 0) return R_OK; return R_ERR; }\n"
        "void     f_void(int a){ (void)a; }\n";

    Pipe p; p.run(src);
    cdi::generation::HarnessGenerator hg(p.sema, p.prog, &p.profile);

    // A typedef of int -> scalar, captured.
    TestProject a = p.build("f_typedef_int", src);
    REQUIRE(a.cuts.size() == 1);
    CHECK(a.cuts[0].returns_scalar);
    std::string ha = render_suite(a, hg.generate_compat_header(), hg.generate_runtime_header());
    CHECK(contains(ha, "ret=%lld"));
    CHECK(!contains(ha, "ret=aggregate"));

    // An enum -> int-compatible -> scalar, captured.
    TestProject e = p.build("f_enum", src);
    REQUIRE(e.cuts.size() == 1);
    CHECK(e.cuts[0].returns_scalar);
    std::string he = render_suite(e, hg.generate_compat_header(), hg.generate_runtime_header());
    CHECK(contains(he, "ret=%lld"));

    // Void must remain non-captured - the fix must not make everything look scalar.
    TestProject v = p.build("f_void", src);
    REQUIRE(v.cuts.size() == 1);
    CHECK(!v.cuts[0].returns_scalar);
    std::string hv = render_suite(v, hg.generate_compat_header(), hg.generate_runtime_header());
    CHECK(!contains(hv, "ret=%lld"));
}

// WI-08 SPIKE (F1, found on the Beacon corpus): a scalar member of a pointed-at struct must be
// drivable as its own input. Before this, a pointer parameter could only be NULL or a zeroed
// buffer, so any boundary living on a member - `st->accumulator + arg` overflowing - was
// unreachable, and the generator reported full decision coverage while never getting near it.
void test_struct_member_is_a_drivable_input() {
    TEST("WI-08 spike: a scalar struct member is driven as its own input");

    const char* src =
        "typedef struct { int accumulator; int other; } acc_t;\n"
        "int add_to(acc_t *st, int arg){ if (st == 0) return -1; st->accumulator += arg; return 0; }\n";

    Pipe p; p.run(src);
    TestProject proj = p.build("add_to", src);
    REQUIRE(proj.cuts.size() == 1);

    // The pointee type is recorded, which is what lets the renderer materialise an object.
    CHECK(proj.cuts[0].params.size() == 2);
    CHECK(!proj.cuts[0].params[0].pointee_type_text.empty());

    // At least one case drives a MEMBER path, not just the pointer.
    bool drives_member = false;
    for (const auto& c : proj.cases)
        for (const auto& in : c.inputs)
            if (in.target == "st->accumulator") drives_member = true;
    CHECK(drives_member);

    // And it renders as a real object the pointer aims at - never a member write through NULL.
    cdi::generation::HarnessGenerator hg(p.sema, p.prog, &p.profile);
    std::string h = render_suite(proj, hg.generate_compat_header(), hg.generate_runtime_header());
    CHECK(contains(h, ".accumulator = ("));
    CHECK(contains(h, "= &cdi_p0_obj"));
}

void test_overflow_guard_yields_a_combination_test() {
    TEST("an overflow guard on a SUM of two inputs is driven by ONE combination test");

    // The canonical range guard: the decision tests a LOCAL that holds `accumulator + arg`, and no
    // single-input test can cross it (MAX + 0 is still in range). The engine must drive BOTH inputs.
    const char* src =
        "typedef struct { int accumulator; int executed; } acc_t;\n"
        "int handle_add(acc_t *st, int arg){\n"
        "  if (st == 0) return -1;\n"
        "  long long r = (long long)st->accumulator + (long long)arg;\n"
        "  if (r > 2147483647 || r < -2147483647 - 1) return -2;\n"
        "  st->accumulator = (int)r; return 0;\n"
        "}\n";

    Pipe p; p.run(src);
    TestProject proj = p.build("handle_add", src);

    // A case exists that sets BOTH the member and the parameter, together, to overflow the sum.
    bool combo = false;
    for (const auto& c : proj.cases) {
        bool drives_member = false, drives_arg = false;
        for (const auto& in : c.inputs) {
            if (in.target == "st->accumulator" && in.value != "0") drives_member = true;
            if (in.target == "arg" && in.value != "0") drives_arg = true;
        }
        if (drives_member && drives_arg) combo = true;
    }
    CHECK(combo);

    // `st->executed` is NOT read by handle_add, so it must never be driven (Phase 1B: read-filter).
    bool drives_unused = false;
    for (const auto& c : proj.cases)
        for (const auto& in : c.inputs)
            if (in.target == "st->executed") drives_unused = true;
    CHECK(!drives_unused);
}

void test_serialize_roundtrip() {
    TEST("TestProject serialises to JSON and deserialises identically");
    const char* src = "extern int g; int svc(int); int work(int x){ g = x; if (x>5) return svc(x); return 0; }";
    Pipe p; p.run(src);
    TestProject proj = p.build("work", src);

    std::string doc = serialize(proj);
    CHECK(contains(doc, "\"schema_version\""));
    CHECK(contains(doc, "\"cases\""));

    TestProject loaded; std::string err;
    REQUIRE(deserialize(doc, loaded, err));
    CHECK(err.empty());
    CHECK(loaded.cases.size() == proj.cases.size());
    CHECK(loaded.cuts.size() == proj.cuts.size());
    CHECK(loaded.cuts[0].name == proj.cuts[0].name);
    CHECK(loaded.cases[0].name == proj.cases[0].name);
    CHECK(loaded.cases[0].requirement_links == proj.cases[0].requirement_links);
    // Re-serialising the loaded project yields the same document (stable round-trip).
    CHECK(serialize(loaded) == doc);
}

void test_schema_migration() {
    TEST("a pre-versioned (v0) document migrates forward and loads");
    // A minimal document WITHOUT schema_version (older shape). Migration must default it.
    const char* v0 =
        "{ \"name\":\"old\", \"profile_id\":\"tasking/tc1.8\","
        "  \"cases\":[ { \"id\":1, \"name\":\"t1\", \"cut\":\"f\", \"category\":\"branch\","
        "    \"requirement_links\":[\"legacy req\"] } ] }";
    TestProject loaded; std::string err;
    REQUIRE(deserialize(v0, loaded, err));
    CHECK(err.empty());
    CHECK(loaded.schema_version == kCurrentSchemaVersion);   // migrated up
    REQUIRE(loaded.cases.size() == 1);
    CHECK(loaded.cases[0].cut == "f");
    CHECK(loaded.cases[0].requirement_links.size() == 1);
}

void test_execution_backend_interface() {
    TEST("IExecutionBackend (host) compiles+runs a trivial harness through the seam");
    HostMsvcBackend backend;
    if (!backend.available()) { std::printf("  [host backend unavailable; SKIP]\n"); CHECK(true); return; }
    const std::string harness =
        "#include <stdio.h>\n"
        "int main(void){ printf(\"CDI_TESTS total=2 passed=2\\n\"); return 0; }\n";
    ExecutionResult r = backend.run(harness);
    CHECK(r.compiled);
    CHECK(r.ran);
    CHECK(r.total_tests == 2);
    CHECK(r.passed_tests == 2);
    CHECK(backend.id() == "host-msvc");
}

void test_end_to_end_model_is_source_of_truth() {
    TEST("M10: generated C is a rendering of a RELOADED TestCase model, and it runs green");
    HostMsvcBackend backend;
    if (!backend.available()) { std::printf("  [host backend unavailable; SKIP]\n"); CHECK(true); return; }

    const char* src =
        "extern int g_out;\n"
        "int svc_read(int id);\n"
        "int classify(int speed, int mode){\n"
        "    g_out = mode;\n"
        "    if (speed > 100) return svc_read(mode) + 1;\n"
        "    if (speed < 0) return -1;\n"
        "    return 0;\n"
        "}\n";
    Pipe p; p.run(src);
    TestProject proj = p.build("classify", src);
    REQUIRE(!proj.cases.empty());

    // Persist, then RELOAD - the model, not the C, is the source of truth.
    std::string doc = serialize(proj);
    TestProject loaded; std::string err;
    REQUIRE(deserialize(doc, loaded, err));

    // Render C from the RELOADED model (compat+runtime are the only compiler-specific inputs).
    cdi::generation::HarnessGenerator hg(p.sema, p.prog, &p.profile);
    std::string harness = render_suite(loaded, hg.generate_compat_header(), hg.generate_runtime_header());

    ExecutionResult r = backend.run(harness);
    if (!(r.compiled && r.ran)) {
        std::printf("  [render/run failed]\n--- compile ---\n%s\n--- run ---\n%s\n",
                    r.compile_log.substr(0,1500).c_str(), r.stdout_text.substr(0,800).c_str());
    } else {
        std::printf("  reloaded-model harness ran: %d/%d tests passed\n", r.passed_tests, r.total_tests);
    }
    CHECK(r.compiled);
    CHECK(r.ran);
    CHECK(r.total_tests > 0);
    CHECK(r.total_tests == r.passed_tests);   // C rendered from the reloaded model runs green
}

}  // namespace

// WI-01 STABLE TEST IDENTITY.
//
// `id` is positional (`cases.size() + 1`) and the name embeds it, so inserting or deleting one test
// renumbers every later one. Edits cannot be reattached after regeneration, history cannot follow a
// test, and diffs are noise. `import_golden` already worked around this by matching on inputs
// rather than id - that workaround was the evidence.
//
// These are the four properties the key has to have to be worth anything.
namespace {

TestCase make_case(const char* cut, const char* target, const char* value) {
    TestCase c;
    c.cut = cut;
    InputValue in; in.target = target; in.value = value;
    c.inputs.push_back(in);
    return c;
}

}  // namespace

void test_identity_is_deterministic_and_content_derived() {
    TEST("WI-01: the same content yields the same key, different content a different one");
    TestCase a = make_case("classify", "speed", "100");
    TestCase b = make_case("classify", "speed", "100");
    TestCase c = make_case("classify", "speed", "101");

    // Determinism is the whole contract: regenerating unchanged source must reproduce the key, or
    // nothing can be reattached to it.
    CHECK(compute_stable_key(a) == compute_stable_key(b));
    CHECK(compute_stable_key(a) != compute_stable_key(c));

    // Position must NOT participate - that is the defect being fixed.
    a.id = 1; a.name = "test_1_boundary";
    b.id = 97; b.name = "test_97_boundary";
    CHECK(compute_stable_key(a) == compute_stable_key(b));
}

void test_identity_ignores_input_order_but_not_stub_behaviour() {
    TEST("WI-01: input order does not change identity; stub RETURNS do");
    TestCase a; a.cut = "f";
    InputValue x; x.target = "x"; x.value = "1";
    InputValue y; y.target = "y"; y.value = "2";
    a.inputs = {x, y};

    TestCase b = a;
    b.inputs = {y, x};                       // same content, emitted the other way round
    CHECK(compute_stable_key(a) == compute_stable_key(b));

    // Two cases with identical inputs but different stub returns ARE different tests, and must not
    // collide - otherwise one would silently inherit the other's baseline.
    TestCase s1 = a, s2 = a;
    StubConfig sc1; sc1.name = "svc"; sc1.configure_return = true; sc1.return_value = 0;
    StubConfig sc2; sc2.name = "svc"; sc2.configure_return = true; sc2.return_value = 1;
    s1.stubs.push_back(sc1);
    s2.stubs.push_back(sc2);
    CHECK(compute_stable_key(s1) != compute_stable_key(s2));

    // An EXPECTATION is an assertion about the test, not the stimulus that defines it. Tightening
    // one must not move the test's identity - that is exactly when the edit must be preserved.
    TestCase e1 = a, e2 = a;
    StubConfig ec1; ec1.name = "svc"; ec1.expect_called = true; ec1.expected_call_count = 1;
    StubConfig ec2; ec2.name = "svc"; ec2.expect_called = true; ec2.expected_call_count = 5;
    e1.stubs.push_back(ec1);
    e2.stubs.push_back(ec2);
    CHECK(compute_stable_key(e1) == compute_stable_key(e2));
}

void test_uid_wins_over_content_key() {
    TEST("WI-01: once a uid is assigned it is authoritative, even if inputs change");
    TestCase c = make_case("f", "a", "1");
    c.stable_key = compute_stable_key(c);
    CHECK(c.identity() == c.stable_key);

    // A manual edit assigns a uid. From then on the engine changing the inputs - which MOVES the
    // content key - must not invalidate the edited test's identity.
    c.uid = "user-0001";
    const std::string before = c.identity();
    c.inputs[0].value = "999";
    c.stable_key = compute_stable_key(c);
    CHECK(c.identity() == before);
    CHECK(c.identity() == "user-0001");
}

void test_identity_survives_serialization_and_v2_documents_load() {
    TEST("WI-01: keys round-trip, and a v2 document loads with empty keys (additive migration)");
    TestProject p; p.name = "idp"; p.source_unit = "cut.c";
    TestCase c = make_case("f", "a", "1");
    c.id = 1; c.name = "t1";
    c.stable_key = compute_stable_key(c);
    c.uid = "user-42";
    p.cases.push_back(c);

    TestProject loaded; std::string err;
    REQUIRE(deserialize(serialize(p), loaded, err));
    REQUIRE(loaded.cases.size() == 1);
    CHECK(loaded.cases[0].stable_key == c.stable_key);
    CHECK(loaded.cases[0].uid == "user-42");
    CHECK(loaded.schema_version == kCurrentSchemaVersion);

    // A v2 document has neither field. It must LOAD - empty keys, not a parse failure - and the
    // case then falls back to input matching until it is regenerated.
    std::string v2 = serialize(p);
    auto strip = [&](const char* key) {
        std::string needle = std::string("\"") + key + "\"";
        std::size_t k = v2.find(needle);
        while (k != std::string::npos) {
            std::size_t end = v2.find(',', k);
            if (end == std::string::npos) break;
            v2.erase(k, end - k + 1);
            k = v2.find(needle);
        }
    };
    strip("stable_key");
    strip("uid");

    TestProject old_doc; std::string err2;
    CHECK(deserialize(v2, old_doc, err2));
    if (!old_doc.cases.empty()) {
        CHECK(old_doc.cases[0].stable_key.empty());
        CHECK(old_doc.cases[0].identity().empty());   // callers must fall back, and can tell
    }
}

// WI-02 OWNERSHIP. Without `origin`, regeneration can only choose between discarding everything
// (losing user work) or discarding nothing (never improving), with no basis for either.
void test_origin_defaults_to_generated_and_round_trips() {
    TEST("WI-02: origin defaults to Generated, round-trips, and a v2 document loads as Generated");

    // Default matters more than it looks: a v2 document has no origin field and every case in one
    // WAS engine-generated. Defaulting to Manual would freeze them against all future regeneration.
    TestCase fresh;
    CHECK(fresh.origin == TestCase::Origin::Generated);
    CHECK(!fresh.user_owned());

    TestProject p; p.name = "orig"; p.source_unit = "cut.c";
    TestCase g = make_case("f", "a", "1"); g.id = 1; g.name = "gen";
    TestCase e = make_case("f", "a", "2"); e.id = 2; e.name = "edt"; e.origin = TestCase::Origin::Edited;
    TestCase m = make_case("f", "a", "3"); m.id = 3; m.name = "man"; m.origin = TestCase::Origin::Manual;
    p.cases = {g, e, m};

    TestProject loaded; std::string err;
    REQUIRE(deserialize(serialize(p), loaded, err));
    REQUIRE(loaded.cases.size() == 3);
    CHECK(loaded.cases[0].origin == TestCase::Origin::Generated);
    CHECK(loaded.cases[1].origin == TestCase::Origin::Edited);
    CHECK(loaded.cases[2].origin == TestCase::Origin::Manual);

    // Only Generated is engine-owned; both other states must be protected from regeneration.
    CHECK(!loaded.cases[0].user_owned());
    CHECK(loaded.cases[1].user_owned());
    CHECK(loaded.cases[2].user_owned());

    // A v2 document has no `origin` at all -> Generated, not a parse failure.
    std::string v2 = serialize(p);
    std::size_t k = v2.find("\"origin\"");
    while (k != std::string::npos) {
        std::size_t end = v2.find(',', k);
        if (end == std::string::npos) break;
        v2.erase(k, end - k + 1);
        k = v2.find("\"origin\"");
    }
    TestProject old_doc; std::string err2;
    REQUIRE(deserialize(v2, old_doc, err2));
    for (const TestCase& c : old_doc.cases) CHECK(c.origin == TestCase::Origin::Generated);
}

void test_unknown_origin_falls_back_to_generated() {
    TEST("WI-02: an unrecognised origin falls back to Generated, never to user-owned");
    // Mis-reading a string must not make the engine believe a test is user-owned and stop
    // regenerating it forever. The safe direction is engine-owned.
    const char* doc =
        "{ \"schema_version\":3, \"name\":\"x\", \"cases\":[ "
        "  { \"id\":1, \"name\":\"t\", \"cut\":\"f\", \"origin\":\"from-the-future\" } ] }";
    TestProject p; std::string err;
    REQUIRE(deserialize(doc, p, err));
    REQUIRE(p.cases.size() == 1);
    CHECK(p.cases[0].origin == TestCase::Origin::Generated);
    CHECK(!p.cases[0].user_owned());
}

// WI-03: `user_expression` was a DEAD FIELD.
//
// It was stored, serialized, folded into the build signature (so writing one forced a rebuild) and
// scored by SelectionEngine (so it changed which tests ran) - and the renderer never emitted it. An
// engineer could author the one assertion they actually cared about and get a harness that silently
// did not check it. Everything around the field worked, which is precisely why nobody noticed.
void test_user_expression_is_rendered() {
    TEST("WI-03: a user-authored assertion reaches the generated C (it used to be dropped)");
    const char* src = "int twice(int a){ return a * 2; }";
    Pipe p; p.run(src);
    TestProject proj = p.build("twice", src);
    REQUIRE(!proj.cases.empty());

    proj.cases[0].oracle.user_expression = "cdi_r >= 0";
    proj.cases[0].oracle.kind = OracleSpec::Kind::User;

    cdi::generation::HarnessGenerator hg(p.sema, p.prog, &p.profile);
    const std::string harness =
        render_suite(proj, hg.generate_compat_header(), hg.generate_runtime_header());

    // Emitted VERBATIM and as a real assertion - not a comment, not a recorded value.
    CHECK(contains(harness, "cdi_r >= 0"));
    CHECK(contains(harness, "cdi_assert(cdi_r >= 0"));

    // And it must REPLACE the smoke assertion for that test rather than sit beside it: a test whose
    // only check is `cdi_assert(1, "executed")` passes no matter what the code does, which this
    // project has already proven by sabotaging a CUT and watching 13/13 still pass.
    const std::size_t at = harness.find("cdi_assert(cdi_r >= 0");
    const std::size_t smoke = harness.find(proj.cases[0].name + " executed");
    CHECK(at != std::string::npos);
    CHECK(smoke == std::string::npos || smoke < at);   // no smoke assertion after the real one
}

// WI-04: provenance is per FIELD, not per record.
//
// `origin` alone can only say "a human touched this", which forces regeneration to choose between
// overwriting their work and freezing the test entirely. Field paths let it do the right thing:
// keep what they changed, take engine improvements everywhere else.
void test_edited_fields_are_tracked_per_field() {
    TEST("WI-04: editing one field marks only that path, and it round-trips");
    TestCase c = make_case("f", "speed", "100");
    CHECK(c.edited_fields.empty());
    CHECK(!c.is_edited("oracle.expected_return"));

    c.mark_edited("oracle.expected_return");
    CHECK(c.is_edited("oracle.expected_return"));

    // ONLY that path. If editing an expectation implicitly marked the inputs, the user would stop
    // receiving generator improvements they never opted out of.
    CHECK(!c.is_edited("inputs.speed"));
    CHECK(c.edited_fields.size() == 1);

    // Idempotent - marking twice is one entry, so re-saving does not grow the document.
    c.mark_edited("oracle.expected_return");
    CHECK(c.edited_fields.size() == 1);

    // Sorted, so the persisted form is byte-stable. A diff is how a user reviews what changed, and
    // insertion-ordered marks would make semantically identical documents differ.
    c.mark_edited("inputs.speed");
    c.mark_edited("aaa.first");
    REQUIRE(c.edited_fields.size() == 3);
    CHECK(c.edited_fields[0] == "aaa.first");
    CHECK(c.edited_fields[1] == "inputs.speed");
    CHECK(c.edited_fields[2] == "oracle.expected_return");

    TestProject p; p.name = "ef"; p.source_unit = "cut.c";
    c.id = 1; c.name = "t1";
    p.cases.push_back(c);
    TestProject loaded; std::string err;
    REQUIRE(deserialize(serialize(p), loaded, err));
    REQUIRE(loaded.cases.size() == 1);
    CHECK(loaded.cases[0].edited_fields == c.edited_fields);
    CHECK(loaded.cases[0].is_edited("inputs.speed"));
}

void test_setting_an_expected_return_marks_only_that_field() {
    TEST("WI-04: set_user_return marks oracle.expected_return and nothing else");
    TestCase c = make_case("f", "speed", "100");
    OracleEngine::set_user_return(c, 42);

    CHECK(c.is_edited("oracle.expected_return"));
    CHECK(c.edited_fields.size() == 1);      // the inputs are still the engine's to improve
    CHECK(c.origin == TestCase::Origin::Edited);
    CHECK(!c.uid.empty());                   // identity pinned at the moment of the edit
}

// WI-05: regeneration must not destroy user edits.
//
// This is the point of WI-01..04. Replacing cases wholesale is correct while every case is
// engine-owned and catastrophic the moment one is not: the engineer's expected value - the only
// thing in the suite encoding what the code SHOULD do - would be silently replaced by what it does.
void test_regeneration_preserves_an_edit_but_refreshes_the_rest() {
    TEST("WI-05: an edited expected value survives regeneration; unedited fields take engine values");

    // BEFORE: a generated case the user then corrected.
    TestProject before;
    TestCase edited = make_case("f", "speed", "100");
    edited.id = 1; edited.name = "t1"; edited.category = "boundary";
    edited.stable_key = compute_stable_key(edited);
    OracleEngine::set_user_return(edited, 7);       // the real edit path, not a synthetic one
    before.cases.push_back(edited);
    REQUIRE(edited.is_edited("oracle.expected_return"));

    // AFTER: the engine regenerates the same case (same content -> same key) and, being an improved
    // generator, produces a different category and its own recorded expectation.
    TestProject after;
    TestCase fresh = make_case("f", "speed", "100");
    fresh.id = 1; fresh.name = "t1"; fresh.category = "boundary-improved";
    fresh.stable_key = compute_stable_key(fresh);
    fresh.oracle.has_expected_return = true;
    fresh.oracle.expected_return = 999;             // what the code DOES - must not win
    fresh.oracle.kind = OracleSpec::Kind::Golden;
    after.cases.push_back(fresh);
    after.cuts.push_back(CutInfo{});
    after.cuts[0].name = "f";

    PreservationReport rep = preserve_edits(after, before);

    CHECK(rep.matched == 1);
    CHECK(rep.fields_preserved == 1);

    REQUIRE(after.cases.size() == 1);
    // THE assertion: the engineer's value wins over the recorded one.
    CHECK(after.cases[0].oracle.expected_return == 7);
    CHECK(after.cases[0].oracle.kind == OracleSpec::Kind::User);   // not demoted back to Golden

    // ...and everything they did NOT edit takes the engine's new value. An edit must not freeze the
    // case, or it becomes a decision to stop receiving improvements.
    CHECK(after.cases[0].category == "boundary-improved");

    // Provenance survives so the NEXT regeneration can find this case too.
    CHECK(after.cases[0].origin == TestCase::Origin::Edited);
    CHECK(!after.cases[0].uid.empty());
    CHECK(after.cases[0].is_edited("oracle.expected_return"));
}

void test_manual_tests_survive_regeneration_and_orphans_are_counted() {
    TEST("WI-05: a manual test is carried across untouched; one whose CUT is gone is flagged");

    TestProject before;
    TestCase manual = make_case("f", "a", "1");
    manual.id = 9; manual.name = "hand_written"; manual.origin = TestCase::Origin::Manual;
    manual.stable_key = compute_stable_key(manual);
    manual.oracle.has_expected_return = true; manual.oracle.expected_return = 5;

    TestCase orphan = make_case("deleted_function", "a", "1");
    orphan.id = 10; orphan.name = "orphan"; orphan.origin = TestCase::Origin::Manual;
    orphan.stable_key = compute_stable_key(orphan);

    before.cases = {manual, orphan};

    // The engine regenerates and produces NEITHER - it never authored them.
    TestProject after;
    after.cuts.push_back(CutInfo{});
    after.cuts[0].name = "f";                       // `deleted_function` is gone from the source

    PreservationReport rep = preserve_edits(after, before);

    CHECK(rep.manual_carried == 2);
    CHECK(after.cases.size() == 2);                 // dropping them would delete user-written tests

    // The orphan is KEPT and COUNTED. Deleting it would destroy work because someone renamed a
    // function; keeping it silently would leave a test that can never compile.
    CHECK(rep.orphaned == 1);

    bool found = false;
    for (const TestCase& c : after.cases)
        if (c.name == "hand_written") {
            found = true;
            CHECK(c.oracle.expected_return == 5);   // untouched
            CHECK(c.origin == TestCase::Origin::Manual);
        }
    CHECK(found);
}

// WI-18: duplication.
//
// The copy is trivial. What it must not carry is not: a duplicate that inherits the original's
// execution history would display a pass it never earned, and in a certification report that is
// worse than no result at all - it is indistinguishable from a genuine one.
void test_a_duplicate_is_a_separate_test_with_no_inherited_results() {
    TEST("WI-18: duplicating a case gives a new identity and NO inherited execution history");

    TestProject p; p.name = "dup"; p.source_unit = "cut.c";
    TestCase src = make_case("f", "speed", "100");
    src.id = 1; src.name = "t1";
    src.stable_key = compute_stable_key(src);
    ExecutionRecord passed;
    passed.result = ExecutionRecord::Result::Pass;
    passed.has_actual_return = true; passed.actual_return = 42;
    src.history.push_back(passed);
    src.last_result = ExecutionRecord::Result::Pass;
    p.cases.push_back(src);

    const std::size_t at = duplicate_case(p, 0);

    REQUIRE(at == 1);                       // inserted next to its original, not at the end
    REQUIRE(p.cases.size() == 2);
    const TestCase& copy = p.cases[1];

    CHECK(copy.name != p.cases[0].name);    // the harness keys verdicts by name; a clash merges them
    CHECK(copy.inputs.size() == src.inputs.size());   // the point of duplicating: same stimulus

    // THE assertion.
    CHECK(copy.history.empty());
    CHECK(copy.last_result == ExecutionRecord::Result::Unknown);

    // A separate identity, and Manual so regeneration keeps it.
    CHECK(copy.origin == TestCase::Origin::Manual);
    CHECK(!copy.uid.empty());
    CHECK(copy.identity() != p.cases[0].identity());

    CHECK(p.cases[0].history.size() == 1);  // the original keeps its own results
}

void test_two_duplicates_of_one_case_do_not_collide() {
    TEST("WI-18: duplicating the same case twice yields two distinct identities");

    TestProject p; p.name = "dup2"; p.source_unit = "cut.c";
    TestCase src = make_case("f", "speed", "100");
    src.id = 1; src.name = "t1"; src.stable_key = compute_stable_key(src);
    p.cases.push_back(src);

    duplicate_case(p, 0);
    duplicate_case(p, 0);

    REQUIRE(p.cases.size() == 3);
    // Content is identical across all three, so a content-derived identity would collapse the two
    // copies into one and lose an edit the first time preservation ran.
    CHECK(p.cases[1].identity() != p.cases[2].identity());
    CHECK(p.cases[1].name != p.cases[2].name);
}

void test_a_duplicate_survives_regeneration() {
    TEST("WI-18: a duplicated case is carried across regeneration, not deleted");

    TestProject before; before.source_unit = "cut.c";
    TestCase src = make_case("f", "speed", "100");
    src.id = 1; src.name = "t1"; src.stable_key = compute_stable_key(src);
    before.cases.push_back(src);
    duplicate_case(before, 0);
    const std::string copy_name = before.cases[1].name;

    // The engine regenerates and produces only what it authored.
    TestProject after;
    TestCase fresh = make_case("f", "speed", "100");
    fresh.id = 1; fresh.name = "t1"; fresh.stable_key = compute_stable_key(fresh);
    after.cases.push_back(fresh);
    after.cuts.push_back(CutInfo{}); after.cuts[0].name = "f";

    preserve_edits(after, before);

    bool found = false;
    for (const TestCase& c : after.cases) if (c.name == copy_name) found = true;
    CHECK(found);      // the engine cannot re-derive it, so absence must not mean "delete"
}

void test_duplicating_out_of_range_changes_nothing() {
    TEST("WI-18: an out-of-range index is refused rather than silently appending");
    TestProject p;
    TestCase src = make_case("f", "a", "1"); src.name = "t1";
    p.cases.push_back(src);
    CHECK(duplicate_case(p, 5) == p.cases.size());
    CHECK(p.cases.size() == 1);
}

void test_generated_cases_are_replaced_freely() {
    TEST("WI-05: an unedited generated case takes the engine's new values entirely");
    TestProject before;
    TestCase gen = make_case("f", "a", "1");
    gen.id = 1; gen.name = "t1"; gen.category = "old";
    gen.stable_key = compute_stable_key(gen);
    gen.oracle.has_expected_return = true; gen.oracle.expected_return = 1;
    before.cases.push_back(gen);

    TestProject after;
    TestCase fresh = make_case("f", "a", "1");
    fresh.id = 1; fresh.name = "t1"; fresh.category = "new";
    fresh.stable_key = compute_stable_key(fresh);
    fresh.oracle.has_expected_return = true; fresh.oracle.expected_return = 2;
    after.cases.push_back(fresh);
    after.cuts.push_back(CutInfo{}); after.cuts[0].name = "f";

    PreservationReport rep = preserve_edits(after, before);

    CHECK(rep.matched == 1);
    CHECK(rep.fields_preserved == 0);          // nothing was edited, so nothing is held back
    CHECK(after.cases[0].oracle.expected_return == 2);
    CHECK(after.cases[0].category == "new");
}

// WI-17: a disabled test is SKIPPED, not deleted.
//
// If disabling simply removed a test, someone could switch off a failing one and the suite would
// report green over a smaller total, with nothing recording that a check had been turned off. For a
// certification tool that evidence is indistinguishable from a suite that genuinely passes.
void test_a_disabled_test_is_skipped_not_dropped() {
    TEST("WI-17: a disabled test is announced as SKIPPED and excluded from the pass total");
    const char* src = "int twice(int a){ return a * 2; }";
    Pipe p; p.run(src);
    TestProject proj = p.build("twice", src);
    REQUIRE(proj.cases.size() >= 2);

    const std::string off = proj.cases[0].name;
    const std::string on  = proj.cases[1].name;
    proj.cases[0].enabled = false;

    cdi::generation::HarnessGenerator hg(p.sema, p.prog, &p.profile);
    const std::string harness =
        render_suite(proj, hg.generate_compat_header(), hg.generate_runtime_header());

    // ANNOUNCED. Silence here is the failure mode - a consumer must be able to see the check exists.
    CHECK(contains(harness, "CDI_RESULT " + off + " SKIPPED"));

    // NOT CALLED. `name();` inside the driver is the invocation; the definition still exists so the
    // harness compiles and the test can be re-enabled without regenerating.
    CHECK(!contains(harness, "int f = " + off + "();"));

    // The enabled one is untouched.
    CHECK(contains(harness, "int f = " + on + "();"));

    // Not counted as a pass: it did not run, and counting it would manufacture assurance from a
    // check that never executed.
    CHECK(!contains(harness, "total++; { int f = " + off + "()"));
}

void test_enabled_defaults_true_and_round_trips() {
    TEST("WI-17: enabled defaults to true, round-trips, and an older document loads enabled");
    TestCase fresh;
    CHECK(fresh.enabled);   // a test that predates the flag was always run

    TestProject p; p.name = "en"; p.source_unit = "cut.c";
    TestCase a = make_case("f", "x", "1"); a.id = 1; a.name = "on";
    TestCase b = make_case("f", "x", "2"); b.id = 2; b.name = "off"; b.enabled = false;
    p.cases = {a, b};

    TestProject loaded; std::string err;
    REQUIRE(deserialize(serialize(p), loaded, err));
    REQUIRE(loaded.cases.size() == 2);
    CHECK(loaded.cases[0].enabled);
    CHECK(!loaded.cases[1].enabled);

    // An older document has no `enabled` key. It must load ENABLED - defaulting the other way would
    // silently switch off an entire existing suite.
    std::string older = serialize(p);
    std::size_t k = older.find("\"enabled\"");
    while (k != std::string::npos) {
        std::size_t end = older.find(',', k);
        if (end == std::string::npos) break;
        older.erase(k, end - k + 1);
        k = older.find("\"enabled\"");
    }
    TestProject old_doc; std::string err2;
    REQUIRE(deserialize(older, old_doc, err2));
    for (const TestCase& c : old_doc.cases) CHECK(c.enabled);
}

void run_m10_testmodel_tests() {
    test_a_disabled_test_is_skipped_not_dropped();
    test_enabled_defaults_true_and_round_trips();
    test_regeneration_preserves_an_edit_but_refreshes_the_rest();
    test_manual_tests_survive_regeneration_and_orphans_are_counted();
    test_generated_cases_are_replaced_freely();
    test_a_duplicate_is_a_separate_test_with_no_inherited_results();
    test_two_duplicates_of_one_case_do_not_collide();
    test_a_duplicate_survives_regeneration();
    test_duplicating_out_of_range_changes_nothing();
    test_edited_fields_are_tracked_per_field();
    test_setting_an_expected_return_marks_only_that_field();
    test_user_expression_is_rendered();
    test_origin_defaults_to_generated_and_round_trips();
    test_unknown_origin_falls_back_to_generated();
    test_identity_is_deterministic_and_content_derived();
    test_identity_ignores_input_order_but_not_stub_behaviour();
    test_uid_wins_over_content_key();
    test_identity_survives_serialization_and_v2_documents_load();
    test_model_built_from_pipeline();
    test_typedef_and_enum_returns_are_captured_not_aggregate();
    test_struct_member_is_a_drivable_input();
    test_overflow_guard_yields_a_combination_test();
    test_serialize_roundtrip();
    test_schema_migration();
    test_execution_backend_interface();
    test_end_to_end_model_is_source_of_truth();
}
