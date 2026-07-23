//==============================================================================
// P1 Stage 6 - Analysis Adapter (engine dependency output -> product::DependencyFacts).
// Covers: translation correctness, empty graph, multiple units, unresolved references, proposal
// mapping, deterministic translation, Product independence (output feeds Product with no back-edge),
// malformed-input errors, and no persistence/lifecycle effect. TRANSLATION ONLY - no analysis.
//==============================================================================

#include "productadapter/dependency_adapter.h"

#include "product/dependency_facts.h"
#include "product/dependency_view.h"
#include "product/test_environment.h"
#include "product/test_environment_store.h"
#include "product/environment_session.h"
#include "product/unit_role.h"

#include "testmodel/dependency_closure.h"
#include "testmodel/linkage_policy.h"

#include "test_harness.h"

#include <filesystem>
#include <string>

namespace fs = std::filesystem;

namespace {

using cdi::core::Status;

// Synthetic ENGINE output (RDL1 shape): event_groups.i references vListInitialise, defined in list.i;
// it also references memcpy, which no unit defines.
cdi::testmodel::DependencyFacts engine_facts() {
    cdi::testmodel::DependencyFacts ef;
    ef.defining_tu["xEventGroupCreate"] = "event_groups.i";
    ef.defining_tu["vEventGroupDelete"] = "event_groups.i";
    ef.defining_tu["vListInitialise"]   = "list.i";
    ef.referenced["event_groups.i"] = { "vListInitialise", "memcpy" };
    return ef;
}

std::string temp_path(const char* tag) {
    static int counter = 0;
    fs::path dir = fs::temp_directory_path() / "cdi_p1_adapter";
    std::error_code ec; fs::create_directories(dir, ec);
    return (dir / (std::string(tag) + "_" + std::to_string(counter++) + ".cdienv.json")).string();
}

void test_p1a_translation_correctness() {
    TEST("P1 Stage6: engine facts translate faithfully into the Product DTO");
    auto r = cdi::adapter::translate(engine_facts());
    REQUIRE(r.has_value());
    const cdi::product::DependencyFacts& pf = r.value();

    // units
    REQUIRE(pf.units.size() == 2);
    CHECK(pf.units[0] == "event_groups.i");        // sorted
    CHECK(pf.units[1] == "list.i");
    // functions (inverted defining_tu, sorted by symbol)
    REQUIRE(pf.functions.at("event_groups.i").size() == 2);
    CHECK(pf.functions.at("event_groups.i")[0] == "vEventGroupDelete");   // sorted
    CHECK(pf.functions.at("list.i")[0] == "vListInitialise");
    // defining_unit / references passed through
    CHECK(pf.defining_unit.at("vListInitialise") == "list.i");
    CHECK(pf.references.at("event_groups.i").count("memcpy") == 1);
    // reason_edges: only the resolved cross-unit edge (vListInitialise -> list.i); memcpy has no def
    REQUIRE(pf.reason_edges.size() == 1);
    CHECK(pf.reason_edges[0].from_unit == "event_groups.i");
    CHECK(pf.reason_edges[0].symbol == "vListInitialise");
    CHECK(pf.reason_edges[0].to_unit == "list.i");
    CHECK(!pf.proposal.has_value());               // no plan supplied
}

void test_p1a_empty_graph() {
    TEST("P1 Stage6: an empty dependency graph translates to empty (valid) facts");
    auto r = cdi::adapter::translate(cdi::testmodel::DependencyFacts{});
    REQUIRE(r.has_value());
    CHECK(r.value().empty());
}

void test_p1a_multiple_units() {
    TEST("P1 Stage6: multiple defining units group correctly");
    cdi::testmodel::DependencyFacts ef;
    ef.defining_tu["a1"] = "a.i"; ef.defining_tu["a2"] = "a.i";
    ef.defining_tu["b1"] = "b.i";
    ef.defining_tu["c1"] = "c.i";
    auto r = cdi::adapter::translate(ef);
    REQUIRE(r.has_value());
    CHECK(r.value().units.size() == 3);
    CHECK(r.value().functions.at("a.i").size() == 2);
    CHECK(r.value().functions.at("b.i").size() == 1);
}

void test_p1a_unresolved_references() {
    TEST("P1 Stage6: a reference with no defining unit yields no edge and no invented fact");
    auto r = cdi::adapter::translate(engine_facts());
    REQUIRE(r.has_value());
    const auto& pf = r.value();
    CHECK(pf.defining_unit.find("memcpy") == pf.defining_unit.end());   // not invented
    for (const auto& e : pf.reason_edges)
        CHECK(e.symbol != "memcpy");                                    // unresolved -> no edge
}

void test_p1a_proposal_mapping() {
    TEST("P1 Stage6: a linkage plan maps to the proposal representation (entry->UUT, stubbed->dependent)");
    cdi::testmodel::LinkagePlan plan;
    plan.entry_tu = "event_groups.i";
    plan.decisions.push_back(cdi::testmodel::LinkageDecision{"event_groups.i", cdi::testmodel::Linkage::Real, "entry"});
    plan.decisions.push_back(cdi::testmodel::LinkageDecision{"list.i", cdi::testmodel::Linkage::Stubbed, "dep"});

    auto r = cdi::adapter::translate(engine_facts(), plan);
    REQUIRE(r.has_value());
    REQUIRE(r.value().proposal.has_value());
    const auto& pr = *r.value().proposal;
    CHECK(pr.unit_roles.at("event_groups.i") == cdi::product::kRoleUUT);
    CHECK(pr.unit_roles.at("list.i") == cdi::product::kRoleStubbedDependent);
}

void test_p1a_deterministic() {
    TEST("P1 Stage6: translation is deterministic");
    auto a = cdi::adapter::translate(engine_facts());
    auto b = cdi::adapter::translate(engine_facts());
    REQUIRE(a.has_value()); REQUIRE(b.has_value());
    CHECK(a.value() == b.value());
}

void test_p1a_from_deps_text() {
    TEST("P1 Stage6: translating the engine's DEF/REF export text reuses the existing parser");
    const std::string tsv =
        "DEF\tevent_groups.i\txEventGroupCreate\n"
        "DEF\tlist.i\tvListInitialise\n"
        "REF\tevent_groups.i\tvListInitialise\n"
        "REF\tevent_groups.i\tmemcpy\n";
    auto r = cdi::adapter::translate_from_deps(tsv);
    REQUIRE(r.has_value());
    CHECK(r.value().defining_unit.at("vListInitialise") == "list.i");
    REQUIRE(r.value().reason_edges.size() == 1);
    CHECK(r.value().reason_edges[0].to_unit == "list.i");
}

void test_p1a_malformed_input_errors() {
    TEST("P1 Stage6: malformed engine data yields a well-defined error, not fabricated facts");
    cdi::testmodel::DependencyFacts bad;
    bad.defining_tu["sym"] = "";                    // empty defining unit
    CHECK(!cdi::adapter::translate(bad).has_value());

    // A plan mentioning an unknown unit errors rather than inventing it.
    cdi::testmodel::LinkagePlan plan;
    plan.entry_tu = "ghost.i";
    plan.decisions.push_back(cdi::testmodel::LinkageDecision{"ghost.i", cdi::testmodel::Linkage::Real, "x"});
    CHECK(!cdi::adapter::translate(engine_facts(), plan).has_value());
}

void test_p1a_product_independence() {
    TEST("P1 Stage6: the adapter output feeds Product with no back-edge (Product consumes plain data)");
    auto r = cdi::adapter::translate(engine_facts());
    REQUIRE(r.has_value());
    cdi::product::TestEnvironment e;
    e.id = "i"; e.name = "n";
    e.units = { cdi::product::Unit{"event_groups.i", std::string(cdi::product::kRoleUUT)} };
    // Product's own pure builder consumes the translated facts - the adapter is not referenced by Product.
    cdi::product::DependencyView v = cdi::product::build_dependency_view(e, r.value());
    REQUIRE(v.units.size() == 1);
    CHECK(v.units[0].functions.size() == 2);        // event_groups.i's two functions
}

void test_p1a_no_persistence_or_lifecycle_effect() {
    TEST("P1 Stage6: translating facts changes nothing about persistence or a session's state");
    const std::string p = temp_path("nolc");
    cdi::product::EnvironmentSession s = cdi::product::EnvironmentSession::create("n");
    s.environment().units = { cdi::product::Unit{"event_groups.i"} };
    CHECK(s.save_as(p) == Status::Ok);
    CHECK(s.state() == cdi::product::EnvironmentState::Clean);

    auto r = cdi::adapter::translate(engine_facts());
    (void)r;
    CHECK(s.state() == cdi::product::EnvironmentState::Clean);            // unaffected
    const std::string out = cdi::product::serialize(s.environment());
    CHECK(out.find("defining_unit") == std::string::npos);              // facts never persisted
}

}  // namespace

void run_p1_adapter_tests() {
    test_p1a_translation_correctness();
    test_p1a_empty_graph();
    test_p1a_multiple_units();
    test_p1a_unresolved_references();
    test_p1a_proposal_mapping();
    test_p1a_deterministic();
    test_p1a_from_deps_text();
    test_p1a_malformed_input_errors();
    test_p1a_product_independence();
    test_p1a_no_persistence_or_lifecycle_effect();
}
