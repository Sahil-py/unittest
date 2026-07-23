//==============================================================================
// P0 Stage 2 - TestEnvironment in-memory domain model.
// Focused tests: default construction, copy/move value semantics, definition equality, and the
// invariants guaranteed purely by construction. NO persistence/serialization/validation tests -
// those belong to later stages.
//==============================================================================

#include "product/test_environment.h"

#include "test_harness.h"

#include <utility>

using namespace cdi::product;

namespace {

// A fully-populated model to exercise value semantics and equality.
TestEnvironment sample() {
    TestEnvironment e;
    e.id          = "id-123";
    e.name        = "queue_unit";
    e.description = "the queue module";
    e.search_list.source_dirs  = {"src", "port"};
    e.search_list.include_dirs = {"include", "config"};
    e.search_list.defines      = {"UNIT_TEST=1", "configUSE_TRACE_FACILITY"};
    e.units = { Unit{"src/queue.c", "UUT"}, Unit{"src/list.c", "UUT"} };
    return e;
}

void test_p0_default_construction() {
    TEST("P0 Stage2: a default TestEnvironment is empty user-intent");
    TestEnvironment e;
    CHECK(e.id.empty());
    CHECK(e.name.empty());
    CHECK(e.description.empty());
    CHECK(e.search_list.source_dirs.empty());
    CHECK(e.search_list.include_dirs.empty());
    CHECK(e.search_list.defines.empty());
    CHECK(e.units.empty());
}

void test_p0_unit_construction_invariant() {
    TEST("P0 Stage2: a default-constructed Unit has role == \"UUT\" (construction invariant)");
    Unit u;
    CHECK(u.role == "UUT");      // guaranteed by the default member initializer, not by any logic
    CHECK(u.path.empty());
    Unit u2{"src/x.c"};          // path set, role defaulted
    CHECK(u2.role == "UUT");
}

void test_p0_copy_semantics() {
    TEST("P0 Stage2: copy produces an equal, independent value");
    TestEnvironment a = sample();
    TestEnvironment b = a;                       // copy
    CHECK(a == b);
    b.units.push_back(Unit{"src/heap.c"});       // mutating the copy must not touch the original
    CHECK(!(a == b));
    CHECK(a.units.size() == 2);
}

void test_p0_move_semantics() {
    TEST("P0 Stage2: move preserves the value");
    TestEnvironment a = sample();
    TestEnvironment snapshot = a;                // reference value
    TestEnvironment moved = std::move(a);        // move
    CHECK(moved == snapshot);                    // the moved-into object holds the original value
}

void test_p0_definition_equality() {
    TEST("P0 Stage2: equality is memberwise and order-sensitive");
    TestEnvironment a = sample();
    TestEnvironment b = sample();
    CHECK(a == b);

    b = sample(); b.name = "other";                        CHECK(!(a == b));  // identity field
    b = sample(); b.id = "id-999";                         CHECK(!(a == b));  // id participates
    b = sample(); b.description = "changed";               CHECK(!(a == b));  // description too
    b = sample(); b.search_list.defines.push_back("X");    CHECK(!(a == b));  // search-list content
    b = sample(); std::swap(b.units[0], b.units[1]);       CHECK(!(a == b));  // UNIT ORDER matters
    b = sample(); b.units[0].role = "StubbedDependent";    CHECK(!(a == b));  // reserved role carried
    b = sample(); std::swap(b.search_list.source_dirs[0],
                            b.search_list.source_dirs[1]);  CHECK(!(a == b));  // search-list ORDER matters
}

}  // namespace

void run_p0_tests() {
    test_p0_default_construction();
    test_p0_unit_construction_invariant();
    test_p0_copy_semantics();
    test_p0_move_semantics();
    test_p0_definition_equality();
}
