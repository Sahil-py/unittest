//==============================================================================
// RDL1 - DependencyClosureBuilder. Computes the minimal transitive implementation closure of a
// translation unit from EXPORTED ANALYSIS FACTS only (EngineCli `deps`: DEF/REF). Lives outside the
// engine; the engine exports facts and makes no linkage decision. Nothing here is FreeRTOS- or
// C-specific: it is a reachability fixpoint over symbol facts.
//
// The corpus validation (real EventGroup/Queue/Task/StreamBuffer closures) is gated on
// CDI_RDL1_DEPS pointing at a `deps` dump, so the suite stays self-contained without it.
//==============================================================================

#include "testmodel/dependency_closure.h"

#include "test_harness.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <set>
#include <sstream>
#include <string>

using namespace cdi::testmodel;

namespace {

DependencyFacts facts_from(const std::string& text) {
    std::istringstream in(text);
    return parse_dependency_facts(in);
}

// Synthetic, domain-free: A refs b (in B); B refs c (in C) -> closure(A) = {A,B,C} transitively.
void test_rdl1_transitive_minimal() {
    TEST("RDL1: closure is transitive and minimal (only reachable TUs)");
    DependencyFacts f = facts_from(
        "DEF\tA\ta_fn\nDEF\tB\tb_fn\nDEF\tC\tc_fn\nDEF\tD\td_fn\n"
        "REF\tA\tb_fn\n"      // A -> B
        "REF\tB\tc_fn\n"      // B -> C   (transitive)
        "REF\tD\ta_fn\n");    // D -> A   (D is NOT reachable FROM A: must be excluded)
    Closure c = DependencyClosureBuilder(f).build("A");
    REQUIRE(c.translation_units.size() == 3);
    CHECK(c.translation_units[0] == "A");        // entry first
    CHECK(c.translation_units[1] == "B");
    CHECK(c.translation_units[2] == "C");        // reached transitively
    // D defines a_fn but nothing in the closure needs D -> minimal
    for (const auto& tu : c.translation_units) CHECK(tu != "D");
}

void test_rdl1_cycles_and_no_duplicate_traversal() {
    TEST("RDL1: cycles terminate safely and each TU is expanded once");
    DependencyFacts f = facts_from(
        "DEF\tA\ta_fn\nDEF\tB\tb_fn\n"
        "REF\tA\tb_fn\n"      // A -> B
        "REF\tB\ta_fn\n");    // B -> A   (cycle)
    Closure c = DependencyClosureBuilder(f).build("A");
    REQUIRE(c.translation_units.size() == 2);    // no infinite loop, no duplicates
    CHECK(c.translation_units[0] == "A");
    CHECK(c.translation_units[1] == "B");
}

void test_rdl1_unresolved_stay_stubs_and_determinism() {
    TEST("RDL1: symbols no TU defines stay stubs; identical facts give identical closures");
    DependencyFacts f = facts_from(
        "DEF\tA\ta_fn\nDEF\tB\tb_fn\n"
        "REF\tA\tb_fn\nREF\tA\tWinApiThing\nREF\tA\tmemcpy\n");
    Closure c1 = DependencyClosureBuilder(f).build("A");
    Closure c2 = DependencyClosureBuilder(f).build("A");
    CHECK(c1.translation_units == c2.translation_units);       // deterministic
    CHECK(c1.unresolved_symbols == c2.unresolved_symbols);
    REQUIRE(c1.unresolved_symbols.size() == 2);
    CHECK(c1.unresolved_symbols[0] == "WinApiThing");          // sorted
    CHECK(c1.unresolved_symbols[1] == "memcpy");               // outside the project -> stays stubbed
    CHECK(c1.translation_units.size() == 2);                   // A + B only
}

void test_rdl1_entry_with_no_refs() {
    TEST("RDL1: a TU with no external references closes over itself alone");
    DependencyFacts f = facts_from("DEF\tA\ta_fn\n");
    Closure c = DependencyClosureBuilder(f).build("A");
    REQUIRE(c.translation_units.size() == 1);
    CHECK(c.translation_units[0] == "A");
    CHECK(c.unresolved_symbols.empty());
}

// Real corpus: compute the closures ADR-026 says are needed. Gated on CDI_RDL1_DEPS.
void test_rdl1_corpus_closures() {
    TEST("RDL1: (optional) real closures for EventGroup/Queue/Task/StreamBuffer via CDI_RDL1_DEPS");
    const char* p = std::getenv("CDI_RDL1_DEPS");
    if (!p || !*p) { CHECK(true); return; }
    std::ifstream in(p);
    if (!in) { CHECK(true); return; }
    DependencyFacts f = parse_dependency_facts(in);
    if (f.empty()) { CHECK(true); return; }
    DependencyClosureBuilder b(f);
    for (const char* e : { "event_groups.i", "queue.i", "tasks.i", "stream_buffer.i" }) {
        Closure c = b.build(e);
        std::string list;
        for (const auto& tu : c.translation_units) { if (!list.empty()) list += " "; list += tu; }
        std::printf("  RDL1_CLOSURE %-18s n=%zu  [%s]  unresolved=%zu\n",
                    e, c.size(), list.c_str(), c.unresolved_symbols.size());
        CHECK(c.translation_units[0] == e);                       // entry first
        std::set<std::string> uniq(c.translation_units.begin(), c.translation_units.end());
        CHECK(uniq.size() == c.translation_units.size());         // each TU linked exactly once
        CHECK(b.build(e).translation_units == c.translation_units);   // deterministic on real facts
    }

    // Task 5 - closure size across every TU in the project, and the cost of computing them all.
    std::set<std::string> tus;
    for (const auto& kv : f.defining_tu) tus.insert(kv.second);
    for (const auto& kv : f.referenced)  tus.insert(kv.first);
    const auto t0 = std::chrono::steady_clock::now();
    std::size_t total = 0, maxsz = 0; std::string largest;
    for (const auto& tu : tus) {
        Closure c = b.build(tu);
        total += c.size();
        if (c.size() > maxsz) { maxsz = c.size(); largest = tu; }
    }
    const double ms = std::chrono::duration<double, std::milli>(
                          std::chrono::steady_clock::now() - t0).count();
    std::printf("  RDL1_STATS tus=%zu avg=%.2f max=%zu largest=%s  all_closures=%.3fms\n",
                tus.size(), (double)total / (double)tus.size(), maxsz, largest.c_str(), ms);
    CHECK(total > 0);
}

}  // namespace

void run_rdl1_tests() {
    test_rdl1_transitive_minimal();
    test_rdl1_cycles_and_no_duplicate_traversal();
    test_rdl1_unresolved_stay_stubs_and_determinism();
    test_rdl1_entry_with_no_refs();
    test_rdl1_corpus_closures();
}
