// Core/graph_traversal.h - THE Graph Traversal Contract (ADR-011).
//
// ===========================================================================
// WHY THIS EXISTS (review finding AR-08)
//
// The model is DELIBERATELY CYCLIC. Not accidentally - cyclic by nature:
//
//   Call graph      void a(){b();}  void b(){a();}        - legal, idiomatic C
//   Type graph      struct node { struct node* next; }    - legal, everywhere
//   Include graph   two headers including each other      - legal, behind guards
//   Alias chains    Symbol.aliasOf -> Symbol
//
// And it is deliberately DEEP: deeply nested expressions and blocks are trees, so a
// visited set does not save you - only an iterative walk does.
//
// Every consumer that walks these graphs naively - the report call-tree renderer, the
// type serializer, the snapshot builder, impact analysis - will INFINITE-LOOP or
// STACK-OVERFLOW on a customer's code. And because Refs make the cycles invisible inside
// any single record, the bug is easy to write and hard to see in review.
//
// So traversal is not a utility. It is a CONTRACT, and it is mandatory:
//
//   FORBIDDEN:  any hand-rolled recursive walk over the six graphs.
//   REQUIRED:   this API.
//
// Enforced by an architecture test. This is not a suggestion.
// ===========================================================================
//
//
// THE SIX RULES (ADR-011 T1..T6), and how each is enforced HERE rather than by discipline
//
//   T1  VISITED SET        - a node is expanded at most once. Structural: the visited set
//                            lives inside traverse(); a caller cannot forget it.
//   T2  DEPTH BOUND        - explicit, always. On exceed: STOP and REPORT. Never silently
//                            truncate.
//   T3  ITERATIVE          - an explicit work stack. NEVER language recursion.
//                            A visited set stops CYCLES but not DEPTH. Statement and
//                            Expression trees are acyclic yet unbounded - a recursive
//                            walker overflows the stack on real embedded code. Both
//                            failure modes must be closed, and only T1+T3 together do it.
//   T4  CYCLES ARE DATA    - a cycle is a back-edge OBSERVATION, not an error.
//                            Recursion is legal C. A tool that errors on mutual recursion
//                            is broken. Only a caller for whom a cycle is genuinely
//                            illegal (a typedef alias cycle) escalates it - see
//                            has_cycle() below.
//   T5  DETERMINISTIC      - successors are visited in SORTED order, never in hash-map or
//                            thread-completion order. Two runs must produce the identical
//                            visit sequence (invariant D1).
//   T6  NODE BUDGET        - a hard cap. Protects the UI and the pipeline from a
//                            pathological graph.
//
//
// AND THE RULE THAT CATCHES PEOPLE OUT:
//
//   A truncated traversal MUST be reported as truncated.
//
// A silently-truncated call graph produces a silently-incomplete stub set, which produces
// a link failure - or worse, a test that PASSES for the wrong reason. The most dangerous
// failure is the one that looks like success. TraversalResult::completed() exists so that
// ignoring truncation requires an explicit act.

#pragma once

#include "core/cancellation.h"
#include "core/status.h"

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

namespace cdi::core {

// Why the traversal stopped.
enum class TraversalOutcome : std::int32_t {
    Completed = 0,          // the whole reachable set was visited
    DepthLimitExceeded,     // T2
    NodeBudgetExceeded,     // T6
    Cancelled,              // the caller asked us to stop
};

[[nodiscard]] const char* to_string(TraversalOutcome o) noexcept;

struct TraversalOptions {
    // Defaults are generous but FINITE. There is no "unlimited" option, deliberately:
    // an unbounded walk of an adversarial or merely enormous graph is how a UI hangs.
    std::uint32_t max_depth = 4096;
    std::uint32_t max_nodes = 1'000'000;

    CancellationToken cancel;
};

// The result of a walk.
//
// It is deliberately impossible to obtain the visited set without also being handed the
// `outcome`. A caller that wants to ignore truncation must do so explicitly.
template <typename NodeId>
struct TraversalResult {
    // Visit order: DFS pre-order, successors sorted (T5). Deterministic.
    std::vector<NodeId> visited;

    // Back-edges: an edge (from -> to) where `to` was still ON THE CURRENT PATH.
    // That is a genuine cycle - not merely a re-visit of an already-finished node.
    //
    // T4: these are DATA, not errors.
    std::vector<std::pair<NodeId, NodeId>> back_edges;

    TraversalOutcome outcome       = TraversalOutcome::Completed;
    std::uint32_t    depth_reached = 0;

    [[nodiscard]] bool completed() const noexcept {
        return outcome == TraversalOutcome::Completed;
    }
    [[nodiscard]] bool has_cycle() const noexcept { return !back_edges.empty(); }
    [[nodiscard]] std::size_t node_count() const noexcept { return visited.size(); }

    // Map a truncated walk onto a Status, for callers that propagate one.
    [[nodiscard]] Status status() const noexcept {
        switch (outcome) {
            case TraversalOutcome::Completed:          return Status::Ok;
            case TraversalOutcome::DepthLimitExceeded: return Status::DepthLimitExceeded;
            case TraversalOutcome::NodeBudgetExceeded: return Status::NodeBudgetExceeded;
            case TraversalOutcome::Cancelled:          return Status::Cancelled;
        }
        return Status::Internal;
    }
};

//==============================================================================
// traverse - the one entry point.
//
// NodeId       : must be copyable, equality-comparable, and TOTALLY ORDERED (for T5).
// SuccessorFn  : void(const NodeId&, std::vector<NodeId>& out)
//                Appends the node's successors to `out`. Order does not matter - we
//                SORT them (T5), so the caller cannot accidentally introduce
//                nondeterminism by iterating an unordered_map.
//
// Iterative DFS with an explicit stack (T3). No recursion anywhere in this function -
// that is the entire point, and it is why a 100,000-deep chain traverses fine here and
// stack-overflows a recursive implementation.
//==============================================================================
template <typename NodeId, typename SuccessorFn>
[[nodiscard]] TraversalResult<NodeId> traverse(const NodeId&    root,
                                               SuccessorFn      successors,
                                               const TraversalOptions& opts = {}) {
    TraversalResult<NodeId> result;

    // A frame in our OWN stack. Not the call stack - that is the whole idea (T3).
    struct Frame {
        NodeId              node;
        std::vector<NodeId> succ;      // sorted successors (T5)
        std::size_t         next = 0;  // index of the next successor to expand
        std::uint32_t       depth = 0;
    };

    // T1: the visited set. `finished` = fully expanded (DFS "black").
    // `on_path`  = currently on the stack (DFS "grey") - an edge INTO one of these is a
    //              genuine back-edge, i.e. a real cycle.
    //
    // Sorted vectors, not unordered_set: for the sizes we traverse this is faster
    // (cache-friendly, no hashing), and - critically - it has NO iteration-order hazard.
    // An unordered_set's order varies between runs, and if it ever leaked into output we
    // would have a D1 violation that is very hard to trace.
    std::vector<NodeId> finished;
    std::vector<NodeId> on_path;

    auto contains = [](const std::vector<NodeId>& v, const NodeId& n) {
        return std::binary_search(v.begin(), v.end(), n);
    };
    auto insert_sorted = [](std::vector<NodeId>& v, const NodeId& n) {
        v.insert(std::lower_bound(v.begin(), v.end(), n), n);
    };
    auto erase_sorted = [](std::vector<NodeId>& v, const NodeId& n) {
        auto it = std::lower_bound(v.begin(), v.end(), n);
        if (it != v.end() && *it == n) v.erase(it);
    };

    std::vector<Frame> stack;

    auto push = [&](const NodeId& n, std::uint32_t depth) {
        Frame f;
        f.node  = n;
        f.depth = depth;

        successors(n, f.succ);

        // T5: DETERMINISTIC ORDER. Sort, and de-duplicate parallel edges.
        //
        // Without this, a successor function backed by an unordered_map would produce a
        // different visit order on every run - and every artifact derived from that order
        // would differ, breaking D1 in a way that looks like a flaky test.
        std::sort(f.succ.begin(), f.succ.end());
        f.succ.erase(std::unique(f.succ.begin(), f.succ.end()), f.succ.end());

        stack.push_back(std::move(f));
        insert_sorted(on_path, n);

        result.visited.push_back(n);
        result.depth_reached = std::max(result.depth_reached, depth);
    };

    push(root, 0);

    while (!stack.empty()) {
        // Cancellation: checked per iteration. A relaxed atomic load - a few nanoseconds,
        // cheap enough that responsiveness is real rather than theoretical.
        if (opts.cancel.is_cancelled()) {
            result.outcome = TraversalOutcome::Cancelled;
            return result;
        }

        // T6: node budget.
        if (result.visited.size() > opts.max_nodes) {
            result.outcome = TraversalOutcome::NodeBudgetExceeded;
            return result;
        }

        Frame& top = stack.back();

        if (top.next >= top.succ.size()) {
            // Fully expanded. Move it from the current path to finished.
            erase_sorted(on_path, top.node);
            insert_sorted(finished, top.node);
            stack.pop_back();
            continue;
        }

        const NodeId next = top.succ[top.next++];

        // T4: CYCLE DETECTION. An edge into a node still ON THE PATH is a genuine cycle.
        //
        // Note what this is NOT: an edge to an already-FINISHED node is merely a
        // re-convergence (a diamond), not a cycle. Conflating the two would report
        // "cycles" in every ordinary DAG - which is how a tool trains its users to
        // ignore its warnings.
        if (contains(on_path, next)) {
            result.back_edges.emplace_back(top.node, next);
            continue;   // do NOT re-expand - this is what makes recursion terminate
        }

        // T1: already fully explored. Skip, but this is not a cycle.
        if (contains(finished, next)) {
            continue;
        }

        // T2: depth bound. Report and STOP - never silently truncate.
        const std::uint32_t child_depth = top.depth + 1;
        if (child_depth > opts.max_depth) {
            result.outcome = TraversalOutcome::DepthLimitExceeded;
            return result;
        }

        push(next, child_depth);
    }

    result.outcome = TraversalOutcome::Completed;
    return result;
}

//==============================================================================
// has_cycle - for the callers where a cycle IS an error.
//
// Almost all cycles are legal (recursion, self-referential structs). But a FEW are not,
// and the canonical case is a typedef alias cycle:
//
//     typedef A B;  typedef B A;     // illegal C - the alias chain never terminates
//
// Those callers escalate to a Diagnostic. Everyone else treats a cycle as data (T4).
//==============================================================================
template <typename NodeId, typename SuccessorFn>
[[nodiscard]] bool has_cycle(const NodeId& root,
                             SuccessorFn   successors,
                             const TraversalOptions& opts = {}) {
    return traverse(root, successors, opts).has_cycle();
}

}  // namespace cdi::core
