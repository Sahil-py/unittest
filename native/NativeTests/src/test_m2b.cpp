//==============================================================================
// M2B tests - Arena, EntityId, and THE CYCLE CORPUS.
//
// The cycle corpus is the point of this milestone. Every case below either HANGS or
// STACK-OVERFLOWS a naive implementation, and every one of them is ordinary, legal,
// everyday C that a customer will hand us on day one.
//
// This is the executable form of ADR-011.
//==============================================================================

#include "core/arena.h"
#include "core/entity_id.h"
#include "core/graph_traversal.h"
#include "core/hash.h"

#include "test_harness.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

using namespace cdi::core;

namespace {

//==============================================================================
// A toy graph, so traversal can be tested with no Model in existence.
//
// Deliberately backed by std::map, whose iteration order is SORTED - so if traversal
// forgot to sort successors (T5), these tests would still pass and we would have proved
// nothing. See test_traversal_order_is_deterministic, which feeds successors in
// DELIBERATELY REVERSED order to catch exactly that.
//==============================================================================
using Node  = int;
using Graph = std::map<Node, std::vector<Node>>;

auto succ_of(const Graph& g) {
    return [&g](const Node& n, std::vector<Node>& out) {
        auto it = g.find(n);
        if (it != g.end()) {
            out.insert(out.end(), it->second.begin(), it->second.end());
        }
    };
}

//==============================================================================
// ARENA
//==============================================================================
void test_arena_allocates_and_aligns() {
    TEST("Arena allocates with correct alignment");
    Arena a;

    auto* p1 = a.create<std::uint32_t>(42u);
    REQUIRE(p1 != nullptr);
    CHECK(*p1 == 42u);
    CHECK(reinterpret_cast<std::uintptr_t>(p1) % alignof(std::uint32_t) == 0);

    // A 16-byte-aligned type must actually land on a 16-byte boundary. Getting this
    // wrong is a perf penalty on x64 and a FAULT on some ARM configurations.
    struct alignas(16) Wide { double a, b; };
    auto* p2 = a.create<Wide>();
    REQUIRE(p2 != nullptr);
    CHECK(reinterpret_cast<std::uintptr_t>(p2) % 16 == 0);

    CHECK(a.bytes_used() > 0);
    CHECK(a.chunk_count() >= 1);
}

void test_arena_grows_across_chunks() {
    TEST("Arena grows across chunks");
    Arena a(256);   // tiny first chunk, to force growth

    std::vector<std::uint64_t*> ptrs;
    for (int i = 0; i < 1000; ++i) {
        auto* p = a.create<std::uint64_t>(static_cast<std::uint64_t>(i));
        REQUIRE(p != nullptr);
        ptrs.push_back(p);
    }
    CHECK(a.chunk_count() > 1);

    // Every earlier pointer must STILL be valid. An arena that reallocated (like a
    // vector) would have invalidated all of them - which is exactly why chunks are
    // append-only and never moved.
    for (int i = 0; i < 1000; ++i) {
        CHECK(*ptrs[static_cast<std::size_t>(i)] == static_cast<std::uint64_t>(i));
    }
}

void test_arena_allocates_arrays() {
    TEST("Arena allocates arrays");
    Arena a;
    std::span<int> arr = a.allocate_array<int>(100);
    REQUIRE(arr.size() == 100);
    for (std::size_t i = 0; i < arr.size(); ++i) arr[i] = static_cast<int>(i);
    CHECK(arr[0] == 0);
    CHECK(arr[99] == 99);
}

void test_arena_copies_strings() {
    TEST("Arena copies strings, NUL-terminated");
    Arena a;
    std::string_view s = a.copy_string("checksum");
    CHECK(s == "checksum");
    CHECK(s.size() == 8);
    CHECK(s.data()[8] == '\0');   // NUL-terminated, so it can go straight to a C API
}

void test_arena_reset_keeps_memory() {
    TEST("Arena reset_keep_memory rewinds without freeing");
    Arena a;
    const std::span<std::uint8_t> block = a.allocate_array<std::uint8_t>(10000);
    REQUIRE(block.size() == 10000);
    const std::size_t reserved = a.bytes_reserved();
    CHECK(a.bytes_used() >= 10000);

    a.reset_keep_memory();
    CHECK(a.bytes_used() == 0);
    CHECK(a.bytes_reserved() == reserved);   // memory retained - no re-faulting pages

    a.reset();
    CHECK(a.bytes_reserved() == 0);          // now actually released
}

//==============================================================================
// ENTITY ID
//==============================================================================
void test_entity_id_is_deterministic() {
    TEST("EntityId is deterministic and content-derived");
    // The SAME entity must produce the SAME id on every run, on every machine.
    // This is what makes incremental diffing and content-addressed caching possible.
    const EntityId a = EntityId::make(EntityKind::Function, "src/util.c", "checksum");
    const EntityId b = EntityId::make(EntityKind::Function, "src/util.c", "checksum");
    CHECK(a == b);
    CHECK(a.hash() == b.hash());
    CHECK(a.valid());
}

void test_entity_id_distinguishes_everything() {
    TEST("EntityId distinguishes kind, scope, name and signature");
    const EntityId fn  = EntityId::make(EntityKind::Function, "s", "n");
    const EntityId var = EntityId::make(EntityKind::Variable, "s", "n");   // kind differs
    const EntityId sc  = EntityId::make(EntityKind::Function, "t", "n");   // scope differs
    const EntityId nm  = EntityId::make(EntityKind::Function, "s", "m");   // name differs
    const EntityId sig = EntityId::make(EntityKind::Function, "s", "n", "(int)");

    CHECK(fn != var);
    CHECK(fn != sc);
    CHECK(fn != nm);
    CHECK(fn != sig);   // overloads/redeclarations must not collide
}

void test_entity_id_length_prefix_prevents_collision() {
    TEST("EntityId hashing is length-prefixed (no {ab,c} vs {a,bc} collision)");
    // Without a length prefix these two DIFFERENT entities would hash identically -
    // silently merging two functions in the model.
    const EntityId a = EntityId::make(EntityKind::Function, "ab", "c");
    const EntityId b = EntityId::make(EntityKind::Function, "a", "bc");
    CHECK(a != b);
}

void test_entity_id_string_form() {
    TEST("EntityId renders the canonical IDM string form");
    const EntityId id = EntityId::make(EntityKind::Function, "src/util.c", "checksum");

    const std::string full = id.to_string_full("src/util.c", "checksum");
    CHECK(full.rfind("fn:src/util.c/checksum#", 0) == 0);   // "fn:<scope>/<name>#<hash>"
    CHECK(full.size() == std::string("fn:src/util.c/checksum#").size() + 16);

    const std::string compact = id.to_string();
    CHECK(compact.rfind("fn:", 0) == 0);

    // Deterministic and locale-invariant: the hex is emitted by hand, never by printf
    // or std::format (both of which can be locale-sensitive).
    CHECK(id.to_string() == compact);
}

void test_entity_id_orders_totally() {
    TEST("EntityId has a total order (for deterministic sorting)");
    const EntityId a = EntityId::make(EntityKind::Function, "s", "a");
    const EntityId b = EntityId::make(EntityKind::Function, "s", "b");
    CHECK((a < b) != (b < a));   // exactly one direction holds - a strict weak ordering
}

//==============================================================================
// ===================== THE CYCLE CORPUS (ADR-011) =========================
//
// Every case here hangs or crashes a naive implementation.
//==============================================================================

void test_cycle_direct_recursion() {
    TEST("CYCLE: direct recursion  void f(){f();}  terminates");
    // The simplest possible infinite loop for a naive walker.
    Graph g{{1, {1}}};

    auto r = traverse(1, succ_of(g));

    CHECK(r.completed());
    CHECK(r.has_cycle());
    CHECK(r.node_count() == 1);              // visited ONCE, not forever
    CHECK(r.back_edges.size() == 1);
    CHECK(r.back_edges[0] == std::make_pair(1, 1));
}

void test_cycle_mutual_recursion() {
    TEST("CYCLE: mutual recursion  a->b->a  terminates (the AR-08 scenario)");
    // void a(){b();}  void b(){a();}
    // This is THE case from the architecture review. Legal, idiomatic C.
    Graph g{{1, {2}}, {2, {1}}};

    auto r = traverse(1, succ_of(g));

    CHECK(r.completed());
    CHECK(r.has_cycle());
    CHECK(r.node_count() == 2);
    CHECK(r.back_edges.size() == 1);
    CHECK(r.back_edges[0] == std::make_pair(2, 1));   // the edge b -> a closes the loop
}

void test_cycle_self_referential_struct() {
    TEST("CYCLE: self-referential struct  struct node { node* next; }  terminates");
    // The type graph equivalent. A driver generator marshalling this type, or a report
    // rendering it, recurses forever without a visited set.
    Graph g{{1, {1}}};   // node -> node (via the pointer member)

    auto r = traverse(1, succ_of(g));

    CHECK(r.completed());
    CHECK(r.has_cycle());
    CHECK(r.node_count() == 1);
}

void test_cycle_mutually_recursive_structs() {
    TEST("CYCLE: mutually-recursive structs  A->B->A  terminates");
    // struct A { struct B* b; };  struct B { struct A* a; };
    Graph g{{1, {2}}, {2, {1}}};

    auto r = traverse(1, succ_of(g));
    CHECK(r.completed());
    CHECK(r.has_cycle());
    CHECK(r.node_count() == 2);
}

void test_cycle_include_graph() {
    TEST("CYCLE: mutually-including headers terminates");
    // a.h includes b.h; b.h includes a.h. Legal behind include guards, and extremely
    // common. The preprocessor's closure walk must terminate.
    Graph g{{1, {2}}, {2, {1}}};
    auto r = traverse(1, succ_of(g));
    CHECK(r.completed());
    CHECK(r.has_cycle());
}

void test_cycle_longer_loop() {
    TEST("CYCLE: a longer loop  a->b->c->d->a  is detected once");
    Graph g{{1, {2}}, {2, {3}}, {3, {4}}, {4, {1}}};

    auto r = traverse(1, succ_of(g));
    CHECK(r.completed());
    CHECK(r.node_count() == 4);
    CHECK(r.back_edges.size() == 1);
    CHECK(r.back_edges[0] == std::make_pair(4, 1));
}

void test_dag_is_not_reported_as_a_cycle() {
    TEST("a DAG (diamond) is NOT reported as a cycle");
    // 1 -> {2,3};  2 -> 4;  3 -> 4.
    //
    // Node 4 is reached TWICE. A naive "have I seen this before?" check would call that
    // a cycle - and then every ordinary DAG would be flagged, which trains users to
    // ignore the warning entirely.
    //
    // A cycle is an edge to a node still ON THE CURRENT PATH. 4 is finished, not on the
    // path. So: no cycle.
    Graph g{{1, {2, 3}}, {2, {4}}, {3, {4}}};

    auto r = traverse(1, succ_of(g));
    CHECK(r.completed());
    CHECK(!r.has_cycle());          // <-- the point
    CHECK(r.node_count() == 4);     // 4 visited once, not twice
}

//------------------------------------------------------------------------------
// T3: ITERATIVE, NOT RECURSIVE.
//
// THE test of this milestone.
//
// A visited set stops CYCLES but not DEPTH. This graph is a straight, acyclic chain of
// 100,000 nodes - a perfectly ordinary shape for deeply nested expressions or a long
// include chain. A RECURSIVE walker stack-overflows here and takes the process with it.
//
// An iterative one does not even notice.
//------------------------------------------------------------------------------
void test_deep_chain_does_not_stack_overflow() {
    TEST("DEPTH: a 100,000-node chain does NOT stack-overflow (T3)");
    constexpr int kDepth = 100000;

    Graph g;
    for (int i = 1; i < kDepth; ++i) {
        g[i] = {i + 1};
    }

    TraversalOptions opts;
    opts.max_depth = kDepth + 10;   // permit the full depth, so we test the WALK, not the bound
    opts.max_nodes = kDepth + 10;

    auto r = traverse(1, succ_of(g), opts);

    CHECK(r.completed());                                     // it survived
    CHECK(r.node_count() == static_cast<std::size_t>(kDepth));
    CHECK(r.depth_reached == static_cast<std::uint32_t>(kDepth - 1));
    CHECK(!r.has_cycle());
}

//------------------------------------------------------------------------------
// T2 / T6: truncation is REPORTED, never silent.
//------------------------------------------------------------------------------
void test_depth_limit_is_reported_not_silent() {
    TEST("T2: exceeding the depth bound is REPORTED, never silently truncated");
    Graph g;
    for (int i = 1; i < 100; ++i) g[i] = {i + 1};

    TraversalOptions opts;
    opts.max_depth = 10;

    auto r = traverse(1, succ_of(g), opts);

    // A silently-truncated call graph produces a silently-incomplete stub set - which
    // produces a link failure, or worse, a test that passes for the wrong reason.
    CHECK(!r.completed());                                        // <-- the caller MUST see this
    CHECK(r.outcome == TraversalOutcome::DepthLimitExceeded);
    CHECK(r.status() == Status::DepthLimitExceeded);
}

void test_node_budget_is_reported_not_silent() {
    TEST("T6: exceeding the node budget is REPORTED, never silently truncated");
    Graph g;
    for (int i = 1; i < 1000; ++i) g[i] = {i + 1};

    TraversalOptions opts;
    opts.max_nodes = 50;

    auto r = traverse(1, succ_of(g), opts);
    CHECK(!r.completed());
    CHECK(r.outcome == TraversalOutcome::NodeBudgetExceeded);
    CHECK(r.status() == Status::NodeBudgetExceeded);
}

void test_cancellation_stops_traversal() {
    TEST("a cancelled traversal stops and reports Cancelled");
    Graph g;
    for (int i = 1; i < 1000; ++i) g[i] = {i + 1};

    CancellationSource src;
    src.cancel();                       // already cancelled before we start

    TraversalOptions opts;
    opts.cancel = src.token();

    auto r = traverse(1, succ_of(g), opts);
    CHECK(r.outcome == TraversalOutcome::Cancelled);
    CHECK(r.status() == Status::Cancelled);
}

//------------------------------------------------------------------------------
// T5: DETERMINISTIC SUCCESSOR ORDER.
//
// The successor function here yields successors in DELIBERATELY REVERSED order. If
// traverse() did not sort them, the visit order would follow the successor function -
// and any output derived from it would differ between runs whenever the underlying
// container's iteration order changed (e.g. an unordered_map).
//------------------------------------------------------------------------------
void test_traversal_order_is_deterministic() {
    TEST("T5: successors are visited in SORTED order, whatever order they arrive in");
    Graph forward{{1, {2, 3, 4}}};

    // Same graph, successors handed over BACKWARDS.
    auto reversed_succ = [](const Node& n, std::vector<Node>& out) {
        if (n == 1) { out.push_back(4); out.push_back(3); out.push_back(2); }
    };

    auto a = traverse(1, succ_of(forward));
    auto b = traverse(1, reversed_succ);

    // Identical visit order despite opposite successor order. THAT is determinism (D1).
    CHECK(a.visited == b.visited);
    REQUIRE(a.visited.size() == 4);
    CHECK(a.visited[0] == 1);
    CHECK(a.visited[1] == 2);
    CHECK(a.visited[2] == 3);
    CHECK(a.visited[3] == 4);
}

void test_parallel_edges_are_deduplicated() {
    TEST("duplicate successor edges do not double-visit");
    Graph g{{1, {2, 2, 2}}, {2, {}}};
    auto r = traverse(1, succ_of(g));
    CHECK(r.completed());
    CHECK(r.node_count() == 2);   // not 4
}

//------------------------------------------------------------------------------
// T4: cycles are DATA - except where they genuinely are not.
//------------------------------------------------------------------------------
void test_has_cycle_helper() {
    TEST("has_cycle(): for a typedef alias cycle, which IS illegal");
    // typedef A B;  typedef B A;   - the alias chain never terminates. THIS one is an
    // error, and the caller escalates it to a Diagnostic. Every other cycle is data.
    Graph illegal{{1, {2}}, {2, {1}}};
    Graph legal{{1, {2}}, {2, {3}}};

    CHECK(has_cycle(1, succ_of(illegal)));
    CHECK(!has_cycle(1, succ_of(legal)));
}

void test_isolated_node() {
    TEST("a node with no successors traverses cleanly");
    Graph g{{1, {}}};
    auto r = traverse(1, succ_of(g));
    CHECK(r.completed());
    CHECK(r.node_count() == 1);
    CHECK(!r.has_cycle());
    CHECK(r.depth_reached == 0);
}

}  // namespace

void run_m2b_tests() {
    // Arena
    test_arena_allocates_and_aligns();
    test_arena_grows_across_chunks();
    test_arena_allocates_arrays();
    test_arena_copies_strings();
    test_arena_reset_keeps_memory();

    // EntityId
    test_entity_id_is_deterministic();
    test_entity_id_distinguishes_everything();
    test_entity_id_length_prefix_prevents_collision();
    test_entity_id_string_form();
    test_entity_id_orders_totally();

    // THE CYCLE CORPUS
    test_cycle_direct_recursion();
    test_cycle_mutual_recursion();
    test_cycle_self_referential_struct();
    test_cycle_mutually_recursive_structs();
    test_cycle_include_graph();
    test_cycle_longer_loop();
    test_dag_is_not_reported_as_a_cycle();

    // The bounds, and their honesty
    test_deep_chain_does_not_stack_overflow();
    test_depth_limit_is_reported_not_silent();
    test_node_budget_is_reported_not_silent();
    test_cancellation_stops_traversal();

    // Determinism
    test_traversal_order_is_deterministic();
    test_parallel_edges_are_deduplicated();

    // Cycle-as-error, where it genuinely is
    test_has_cycle_helper();
    test_isolated_node();
}
