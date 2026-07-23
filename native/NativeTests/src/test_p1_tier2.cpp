//==============================================================================
// P1 Stage 5 - Tier-2 (fact-aware) validation.
// Covers: valid environment, dangling stub decisions (0020), missing functions (0021), unresolved
// references (0022), deterministic diagnostics, Tier-1 still unchanged, no persistence, no lifecycle
// interaction. NO adapter, NO engine, NO proposals, NO repairs, NO persistence/lifecycle changes.
//==============================================================================

#include "product/test_environment.h"
#include "product/test_environment_store.h"
#include "product/test_environment_validation.h"
#include "product/environment_session.h"
#include "product/dependency_facts.h"
#include "product/unit_role.h"
#include "product/stub_decision.h"

#include "test_harness.h"

#include <filesystem>
#include <string>
#include <string_view>

using namespace cdi::product;
namespace fs = std::filesystem;

namespace {

using cdi::core::Status;
using cdi::core::DiagnosticSink;
using cdi::core::Severity;

std::string temp_path(const char* tag) {
    static int counter = 0;
    fs::path dir = fs::temp_directory_path() / "cdi_p1_tier2";
    std::error_code ec; fs::create_directories(dir, ec);
    return (dir / (std::string(tag) + "_" + std::to_string(counter++) + ".cdienv.json")).string();
}

bool has_code(DiagnosticSink& sink, const char* code) {
    for (const auto& d : sink.sorted())
        if (std::string_view(d.code.value) == code) return true;
    return false;
}

// A fully-consistent environment + facts: UUT defines functions, decision targets a real function,
// every referenced symbol is defined by a unit -> no Tier-2 findings.
TestEnvironment consistent_env() {
    TestEnvironment e;
    e.id = "i"; e.name = "n";
    e.units = { Unit{"queue.c", std::string(kRoleUUT)},
                Unit{"list.c",  std::string(kRoleStubbedDependent)} };
    e.stub_decisions = { StubDecision{"queue.c", "foo", std::string(kStateStubbed)} };
    return e;
}
DependencyFacts consistent_facts() {
    DependencyFacts f;
    f.units = { "queue.c", "list.c" };
    f.functions["queue.c"] = { "foo", "bar" };
    f.functions["list.c"]  = { "vListInitialise" };
    f.defining_unit["foo"] = "queue.c";
    f.defining_unit["bar"] = "queue.c";
    f.defining_unit["vListInitialise"] = "list.c";
    f.references["queue.c"] = { "vListInitialise" };   // resolved (defined by list.c)
    return f;
}

void test_p1t2_valid_environment_clean() {
    TEST("P1 Stage5: a consistent environment + facts yields no Tier-2 diagnostics");
    DiagnosticSink sink;
    validate(consistent_env(), consistent_facts(), sink);
    CHECK(!has_code(sink, "CDI-CONFIG-0020"));
    CHECK(!has_code(sink, "CDI-CONFIG-0021"));
    CHECK(!has_code(sink, "CDI-CONFIG-0022"));
    CHECK(!sink.has_blocking());
}

void test_p1t2_dangling_stub_decision() {
    TEST("P1 Stage5: a stub decision on a function analysis doesn't find is a dangling Warning (0020)");
    TestEnvironment e = consistent_env();
    e.stub_decisions.push_back(StubDecision{"queue.c", "ghost", std::string(kStateStubbed)});  // not in facts
    DiagnosticSink sink;
    validate(e, consistent_facts(), sink);
    CHECK(has_code(sink, "CDI-CONFIG-0020"));
    CHECK(sink.count(Severity::Warning) >= 1);
    CHECK(!sink.has_blocking());
}

void test_p1t2_dangling_only_when_unit_analyzed() {
    TEST("P1 Stage5: a decision on an un-analyzed unit is NOT flagged dangling (absence != dangling)");
    TestEnvironment e;
    e.id = "i"; e.name = "n";
    e.units = { Unit{"queue.c", std::string(kRoleUUT)} };
    e.stub_decisions = { StubDecision{"other.c", "x", std::string(kStateStubbed)} };  // other.c not in facts
    DependencyFacts f = consistent_facts();   // covers queue.c/list.c only
    DiagnosticSink sink;
    validate(e, f, sink);
    CHECK(!has_code(sink, "CDI-CONFIG-0020"));   // other.c not analyzed -> cannot assert dangling
}

void test_p1t2_uut_defines_no_functions() {
    TEST("P1 Stage5: a UUT that analysis shows defines no functions is a Warning (0021)");
    TestEnvironment e;
    e.id = "i"; e.name = "n";
    e.units = { Unit{"empty.c", std::string(kRoleUUT)} };
    DependencyFacts f;
    f.units = { "empty.c" };
    f.functions["empty.c"] = {};                 // analyzed, defines nothing
    DiagnosticSink sink;
    validate(e, f, sink);
    CHECK(has_code(sink, "CDI-CONFIG-0021"));
    CHECK(!sink.has_blocking());
}

void test_p1t2_unresolved_reference() {
    TEST("P1 Stage5: a referenced function defined by no unit is an Info (0022)");
    TestEnvironment e = consistent_env();
    DependencyFacts f = consistent_facts();
    f.references["queue.c"].insert("memcpy");    // not in defining_unit
    DiagnosticSink sink;
    validate(e, f, sink);
    CHECK(has_code(sink, "CDI-CONFIG-0022"));
    CHECK(sink.count(Severity::Info) >= 1);
    CHECK(!sink.has_blocking());
}

void test_p1t2_deterministic() {
    TEST("P1 Stage5: Tier-2 diagnostics are deterministic");
    TestEnvironment e = consistent_env();
    e.stub_decisions.push_back(StubDecision{"queue.c", "ghost", std::string(kStateStubbed)});
    DependencyFacts f = consistent_facts();
    f.references["queue.c"].insert("memcpy");
    DiagnosticSink s1, s2;
    validate(e, f, s1);
    validate(e, f, s2);
    CHECK(s1.content_hash() == s2.content_hash());
    CHECK(s1.count() == s2.count());
}

void test_p1t2_tier1_unchanged() {
    TEST("P1 Stage5: Tier-1 is unchanged; the fact-aware overload also runs Tier-1; empty facts == Tier-1");
    TestEnvironment e;
    e.id = "i"; e.name = "n";
    e.units = { Unit{"a.c"}, Unit{"a.c"} };      // duplicate unit -> Tier-1 rule 0005

    DiagnosticSink t1;                            // fact-free overload (Tier-1 only)
    validate(e, t1);
    CHECK(has_code(t1, "CDI-CONFIG-0005"));       // Tier-1 still fires
    CHECK(!has_code(t1, "CDI-CONFIG-0020"));      // and no Tier-2 codes in the fact-free overload

    DiagnosticSink t2;                            // fact-aware overload runs Tier-1 too
    validate(e, consistent_facts(), t2);
    CHECK(has_code(t2, "CDI-CONFIG-0005"));       // Tier-1 reused, unchanged

    DiagnosticSink empty;                         // empty facts => behaves as Tier-1
    validate(e, DependencyFacts{}, empty);
    CHECK(empty.content_hash() == t1.content_hash());
}

void test_p1t2_no_persistence() {
    TEST("P1 Stage5: Tier-2 changes nothing about persistence - no fact keys in a serialized environment");
    const std::string s = serialize(consistent_env());
    CHECK(s.find("defining_unit") == std::string::npos);
    CHECK(s.find("references")    == std::string::npos);
    CHECK(s.find("CDI-CONFIG")    == std::string::npos);   // diagnostics are never persisted
}

void test_p1t2_no_lifecycle_interaction() {
    TEST("P1 Stage5: running Tier-2 does not touch a session's state or dirty tracking");
    const std::string p = temp_path("nolc");
    EnvironmentSession s = EnvironmentSession::create("n");
    s.environment() = consistent_env();
    CHECK(s.save_as(p) == Status::Ok);
    CHECK(s.state() == EnvironmentState::Clean);

    DiagnosticSink sink;
    validate(s.environment(), consistent_facts(), sink);   // const env: cannot mutate
    CHECK(s.state() == EnvironmentState::Clean);
}

}  // namespace

void run_p1_tier2_tests() {
    test_p1t2_valid_environment_clean();
    test_p1t2_dangling_stub_decision();
    test_p1t2_dangling_only_when_unit_analyzed();
    test_p1t2_uut_defines_no_functions();
    test_p1t2_unresolved_reference();
    test_p1t2_deterministic();
    test_p1t2_tier1_unchanged();
    test_p1t2_no_persistence();
    test_p1t2_no_lifecycle_interaction();
}
