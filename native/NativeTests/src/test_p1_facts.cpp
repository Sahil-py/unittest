//==============================================================================
// P1 Stage 3 - DependencyFacts DTO (transient derived data, TYPE ONLY).
// Covers: value semantics, copy/move, equality, deterministic ordering, a documentation example,
// zero persistence (facts never appear in a serialized environment), and no lifecycle interaction.
// NO population, NO analysis, NO adapter, NO Dependency View, NO persistence of facts.
//==============================================================================

#include "product/dependency_facts.h"
#include "product/test_environment.h"
#include "product/test_environment_store.h"
#include "product/environment_session.h"

#include "test_harness.h"

#include <filesystem>
#include <string>
#include <utility>

using namespace cdi::product;
namespace fs = std::filesystem;

namespace {

using cdi::core::Status;

std::string temp_path(const char* tag) {
    static int counter = 0;
    fs::path dir = fs::temp_directory_path() / "cdi_p1_facts";
    std::error_code ec; fs::create_directories(dir, ec);
    return (dir / (std::string(tag) + "_" + std::to_string(counter++) + ".cdienv.json")).string();
}

// A small, realistic facts value (the ADR-026 example: event_groups.i references vListInitialise,
// which is defined in list.i). This is a HAND-BUILT value - Stage 3 does no analysis.
DependencyFacts example_facts() {
    DependencyFacts f;
    f.units = { "event_groups.i", "list.i" };
    f.functions["event_groups.i"] = { "xEventGroupCreate", "vEventGroupDelete" };
    f.functions["list.i"]         = { "vListInitialise" };
    f.defining_unit["vListInitialise"]  = "list.i";
    f.defining_unit["xEventGroupCreate"] = "event_groups.i";
    f.references["event_groups.i"] = { "vListInitialise" };
    f.reason_edges = { ReasonEdge{"event_groups.i", "vListInitialise", "list.i"} };
    IsolationProposal p;
    p.unit_roles["event_groups.i"] = "UUT";
    p.unit_roles["list.i"]         = "StubbedDependent";
    p.function_states[FunctionRef{"list.i", "vListInitialise"}] = "real";
    f.proposal = std::move(p);
    return f;
}

void test_p1f_value_semantics_and_copy() {
    TEST("P1 Stage3: DependencyFacts has value semantics; copies are equal and independent");
    DependencyFacts a = example_facts();
    DependencyFacts b = a;                              // copy
    CHECK(a == b);
    b.units.push_back("extra.i");                       // mutating the copy leaves the original alone
    CHECK(!(a == b));
    CHECK(a.units.size() == 2);
}

void test_p1f_move_semantics() {
    TEST("P1 Stage3: move preserves the value");
    DependencyFacts a = example_facts();
    DependencyFacts snapshot = a;
    DependencyFacts moved = std::move(a);
    CHECK(moved == snapshot);
}

void test_p1f_equality_is_memberwise() {
    TEST("P1 Stage3: equality is memberwise across every field");
    DependencyFacts a = example_facts();
    DependencyFacts b = example_facts();
    CHECK(a == b);

    b = example_facts(); b.functions["list.i"].push_back("extra");           CHECK(!(a == b));
    b = example_facts(); b.defining_unit["x"] = "y";                          CHECK(!(a == b));
    b = example_facts(); b.references["list.i"].insert("z");                  CHECK(!(a == b));
    b = example_facts(); b.reason_edges.push_back(ReasonEdge{"a","b","c"});   CHECK(!(a == b));
    b = example_facts(); b.proposal.reset();                                  CHECK(!(a == b));
    b = example_facts(); b.proposal->unit_roles["list.i"] = "DontStub";       CHECK(!(a == b));
}

void test_p1f_deterministic_ordering() {
    TEST("P1 Stage3: ordered containers make equality insertion-order-independent; vectors are ordered");
    // Maps/sets are keyed and sorted -> the SAME entries inserted in a DIFFERENT order compare equal.
    DependencyFacts a, b;
    a.defining_unit["x"] = "u"; a.defining_unit["y"] = "v";
    b.defining_unit["y"] = "v"; b.defining_unit["x"] = "u";   // reverse insertion order
    CHECK(a == b);

    IsolationProposal pa, pb;
    pa.function_states[FunctionRef{"u","f"}] = "real";
    pa.function_states[FunctionRef{"u","g"}] = "stubbed";
    pb.function_states[FunctionRef{"u","g"}] = "stubbed";     // reverse order
    pb.function_states[FunctionRef{"u","f"}] = "real";
    CHECK(pa == pb);

    // Vectors are order-sensitive (the producer's order is meaningful and preserved).
    DependencyFacts c, d;
    c.units = { "a.i", "b.i" };
    d.units = { "b.i", "a.i" };
    CHECK(!(c == d));
}

void test_p1f_documentation_example() {
    TEST("P1 Stage3: the documentation example is representable and readable");
    DependencyFacts f = example_facts();
    CHECK(!f.empty());
    CHECK(f.defining_unit.at("vListInitialise") == "list.i");        // symbol -> defining unit
    CHECK(f.functions.at("list.i").front() == "vListInitialise");    // functions per unit
    CHECK(f.references.at("event_groups.i").count("vListInitialise") == 1);
    REQUIRE(f.reason_edges.size() == 1);
    CHECK(f.reason_edges[0].to_unit == "list.i");                    // reason-for-dependency
    REQUIRE(f.proposal.has_value());
    CHECK(f.proposal->unit_roles.at("list.i") == "StubbedDependent");// proposal (representation only)

    DependencyFacts empty;
    CHECK(empty.empty());
}

void test_p1f_zero_persistence() {
    TEST("P1 Stage3: facts are never persisted - none of their keys appear in a serialized environment");
    TestEnvironment e; e.id = "i"; e.name = "n";
    e.units = { Unit{"a.c"} };
    const std::string s = serialize(e);
    CHECK(s.find("defining_unit") == std::string::npos);
    CHECK(s.find("reason_edges")  == std::string::npos);
    CHECK(s.find("proposal")      == std::string::npos);
    CHECK(s.find("references")    == std::string::npos);
    // The environment schema deliberately has no facts fields; there is no serializer for DependencyFacts.
}

void test_p1f_no_lifecycle_interaction() {
    TEST("P1 Stage3: DependencyFacts is unrelated to a session's state and dirty tracking");
    const std::string p = temp_path("nolc");
    EnvironmentSession s = EnvironmentSession::create("n");
    s.environment().units = { Unit{"a.c"} };
    CHECK(s.save_as(p) == Status::Ok);
    CHECK(s.state() == EnvironmentState::Clean);

    DependencyFacts f = example_facts();    // building/holding facts touches nothing in the session
    (void)f;
    CHECK(s.state() == EnvironmentState::Clean);   // still clean - facts are not part of the model
}

}  // namespace

void run_p1_facts_tests() {
    test_p1f_value_semantics_and_copy();
    test_p1f_move_semantics();
    test_p1f_equality_is_memberwise();
    test_p1f_deterministic_ordering();
    test_p1f_documentation_example();
    test_p1f_zero_persistence();
    test_p1f_no_lifecycle_interaction();
}
