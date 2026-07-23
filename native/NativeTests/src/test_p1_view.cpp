//==============================================================================
// P1 Stage 4 - Dependency View (transient projection over TestEnvironment + DependencyFacts).
// Covers: projection correctness from synthetic facts, lookups, deterministic ordering,
// rebuildability, no persistence, no lifecycle interaction, no modification of TestEnvironment.
// NO analysis, NO adapter, NO engine, NO proposal generation, NO fact-aware validation.
//==============================================================================

#include "product/dependency_view.h"
#include "product/dependency_facts.h"
#include "product/test_environment.h"
#include "product/test_environment_store.h"
#include "product/environment_session.h"
#include "product/unit_role.h"
#include "product/stub_decision.h"

#include "test_harness.h"

#include <filesystem>
#include <string>

using namespace cdi::product;
namespace fs = std::filesystem;

namespace {

using cdi::core::Status;

std::string temp_path(const char* tag) {
    static int counter = 0;
    fs::path dir = fs::temp_directory_path() / "cdi_p1_view";
    std::error_code ec; fs::create_directories(dir, ec);
    return (dir / (std::string(tag) + "_" + std::to_string(counter++) + ".cdienv.json")).string();
}

// A synthetic environment: queue.c is a UUT with an override on foo; list.c is a stubbed dependent.
TestEnvironment sample_env() {
    TestEnvironment e;
    e.id = "i"; e.name = "n";
    e.units = { Unit{"queue.c", std::string(kRoleUUT)},
                Unit{"list.c",  std::string(kRoleStubbedDependent)} };
    e.stub_decisions = { StubDecision{"queue.c", "foo", std::string(kStateStubbed)} };
    return e;
}

// Synthetic, HAND-BUILT facts (Stage 4 performs no analysis).
DependencyFacts sample_facts() {
    DependencyFacts f;
    f.units = { "queue.c", "list.c" };
    f.functions["queue.c"] = { "foo", "bar" };
    f.functions["list.c"]  = { "vListInitialise" };
    f.defining_unit["foo"] = "queue.c";
    f.defining_unit["bar"] = "queue.c";
    f.defining_unit["vListInitialise"] = "list.c";
    f.references["queue.c"] = { "vListInitialise", "memcpy" };   // memcpy defined by no unit
    f.reason_edges = { ReasonEdge{"queue.c", "vListInitialise", "list.c"} };
    return f;
}

void test_p1v_projection_correctness() {
    TEST("P1 Stage4: the view projects units, functions, effective isolation, reasons, prototype-only");
    DependencyView v = build_dependency_view(sample_env(), sample_facts());

    REQUIRE(v.units.size() == 2);
    CHECK(v.units[0].path == "queue.c");                 // environment order preserved
    CHECK(v.units[0].role == kRoleUUT);
    REQUIRE(v.units[0].functions.size() == 2);

    // foo: explicit override -> stubbed, overridden=true.
    CHECK(v.units[0].functions[0].name == "foo");
    CHECK(v.units[0].functions[0].effective_state == kStateStubbed);
    CHECK(v.units[0].functions[0].overridden);
    // bar: no override, UUT role -> real.
    CHECK(v.units[0].functions[1].name == "bar");
    CHECK(v.units[0].functions[1].effective_state == kStateReal);
    CHECK(!v.units[0].functions[1].overridden);

    // list.c: StubbedDependent role -> its functions default to stubbed.
    CHECK(v.units[1].path == "list.c");
    REQUIRE(v.units[1].functions.size() == 1);
    CHECK(v.units[1].functions[0].effective_state == kStateStubbed);
    CHECK(!v.units[1].functions[0].overridden);

    // Reason-for-dependency lands on list.c.
    REQUIRE(v.units[1].reasons.size() == 1);
    CHECK(v.units[1].reasons[0].from_unit == "queue.c");
    CHECK(v.units[1].reasons[0].symbol == "vListInitialise");
    CHECK(v.units[0].reasons.empty());                   // nothing depends on the UUT here

    // Prototype-only: memcpy is referenced but defined by no unit.
    REQUIRE(v.prototype_only.size() == 1);
    CHECK(v.prototype_only[0] == "memcpy");
}

void test_p1v_dontstub_defaults_to_real() {
    TEST("P1 Stage4: a DontStub unit's functions default to real");
    TestEnvironment e;
    e.id = "i"; e.name = "n";
    e.units = { Unit{"port.c", std::string(kRoleDontStub)} };
    DependencyFacts f;
    f.functions["port.c"] = { "vPortEnter" };
    DependencyView v = build_dependency_view(e, f);
    REQUIRE(v.units.size() == 1);
    REQUIRE(v.units[0].functions.size() == 1);
    CHECK(v.units[0].functions[0].effective_state == kStateReal);
}

void test_p1v_lookups() {
    TEST("P1 Stage4: find_unit / find_function locate nodes; misses return nullptr");
    DependencyView v = build_dependency_view(sample_env(), sample_facts());
    const UnitNode* u = v.find_unit("queue.c");
    REQUIRE(u != nullptr);
    CHECK(u->find_function("foo") != nullptr);
    CHECK(u->find_function("nope") == nullptr);
    CHECK(v.find_unit("ghost.c") == nullptr);
}

void test_p1v_deterministic_and_rebuildable() {
    TEST("P1 Stage4: building twice from the same inputs yields an equal view; prototype-only is sorted");
    TestEnvironment e = sample_env();
    DependencyFacts f = sample_facts();
    DependencyView a = build_dependency_view(e, f);
    DependencyView b = build_dependency_view(e, f);   // rebuild
    CHECK(a == b);

    // prototype-only is sorted/deduped regardless of reference insertion order.
    DependencyFacts f2 = sample_facts();
    f2.references["list.c"] = { "zzz", "aaa" };        // neither defined by a unit
    DependencyView c = build_dependency_view(e, f2);
    REQUIRE(c.prototype_only.size() == 3);
    CHECK(c.prototype_only[0] == "aaa");               // sorted
    CHECK(c.prototype_only[1] == "memcpy");
    CHECK(c.prototype_only[2] == "zzz");

    // Different facts -> a different view (rebuild reflects current inputs).
    CHECK(!(a == c));
}

void test_p1v_does_not_modify_environment() {
    TEST("P1 Stage4: building the view does not modify the TestEnvironment");
    TestEnvironment e = sample_env();
    const TestEnvironment before = e;
    (void)build_dependency_view(e, sample_facts());
    CHECK(e == before);                                // const input, unchanged
}

void test_p1v_no_persistence() {
    TEST("P1 Stage4: the view is never persisted - none of its shape appears in a serialized environment");
    const std::string s = serialize(sample_env());
    CHECK(s.find("effective_state") == std::string::npos);
    CHECK(s.find("prototype_only")  == std::string::npos);
    CHECK(s.find("reasons")         == std::string::npos);
    // There is no serializer for DependencyView and TestEnvironment holds no view.
}

void test_p1v_no_lifecycle_interaction() {
    TEST("P1 Stage4: building a view does not affect a session's state or dirty tracking");
    const std::string p = temp_path("nolc");
    EnvironmentSession s = EnvironmentSession::create("n");
    s.environment() = sample_env();
    CHECK(s.save_as(p) == Status::Ok);
    CHECK(s.state() == EnvironmentState::Clean);

    DependencyView v = build_dependency_view(s.environment(), sample_facts());
    (void)v;
    CHECK(s.state() == EnvironmentState::Clean);       // building a view changes nothing in the session
}

}  // namespace

void run_p1_view_tests() {
    test_p1v_projection_correctness();
    test_p1v_dontstub_defaults_to_real();
    test_p1v_lookups();
    test_p1v_deterministic_and_rebuildable();
    test_p1v_does_not_modify_environment();
    test_p1v_no_persistence();
    test_p1v_no_lifecycle_interaction();
}
