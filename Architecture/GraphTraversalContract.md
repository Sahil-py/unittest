# Graph Traversal Contract

> **Version:** 1.1 (new document)
> **Modified because:** Accepted Finding **AR-08 — Graph Traversal Contract**
> **Reason:** The Internal Data Model is intentionally **cyclic** (recursion in the call graph, self-referential types, alias chains, include cycles). v1.0 mandated a bounded-depth walk only for the call-graph slice. Every other consumer — report call-tree renderer, type serializer, snapshot builder, interface analyzer, impact analysis — was free to walk these graphs naively and could infinite-loop or stack-overflow. Because `Ref<>` makes cycles invisible inside any single record, this is an easy defect to introduce and a hard one to see in review.
> **Backward Compatibility:** **Fully compatible.** This document adds **no entity, no module, and no field**. It codifies a *behavioral obligation* on existing consumers of existing graphs. No stored data changes. **No schema bump required** (it is a contract, not a shape).
> **Migration Notes:** See [MigrationNotes.md](../MigrationNotes.md#ar-08--graph-traversal-contract). Existing/planned traversal code must be routed through the contract; no data migration.

---

## 1. Scope — the six graphs

Every graph in the IDM that can contain a cycle or unbounded depth is governed by this contract. There are exactly six:

| # | Graph | Nodes | Edges | Cycles possible? | Source of cycles |
|---|---|---|---|---|---|
| G1 | **Call Graph** | `Function` | `CallSite` (caller→callee) | **Yes** | Direct recursion, mutual recursion, indirect calls |
| G2 | **Reference Graph** | `Symbol` | `Reference` (use-site), `Symbol.aliasOf` | **Yes** | Alias chains, self-referencing symbols |
| G3 | **Type Graph** | `Type` (+ subtypes) | `PointerType.pointee`, `ArrayType.element`, `Struct/Union.fields[].type`, `Typedef.underlyingType`, `FunctionPointerType.returnType/parameterTypes` | **Yes** | Self-referential records (`struct node { struct node* next; }`), mutually-recursive types |
| G4 | **Statement Tree** | `Statement` | `parent` / `children` | No (tree) — but **unbounded depth** | Deeply nested blocks; malformed parent links |
| G5 | **Expression Tree** | `Expression` | `operands` | No (tree) — but **unbounded depth** | Deeply nested expressions |
| G6 | **Include Graph** | `File` | `Include.resolvedFile` | **Yes** | Mutually-including headers (legal behind include guards) |

G4/G5 are trees *by construction*, but the contract still applies: depth is unbounded (recursion-descent stack overflow) and a corrupted `parent`/`children` link would turn a tree into a cycle. **They are not exempt.**

---

## 2. The contract (normative)

**Every traversal of G1–G6, in every module, MUST go through the shared traversal service and MUST satisfy all six rules.** No module may hand-roll a recursive walk over these graphs.

| Rule | Obligation |
|---|---|
| **T1 — Visited set** | Every traversal maintains a visited set keyed by `EntityId`. A node is expanded **at most once** per traversal. Re-encountering a visited node yields a **back-edge event**, never re-expansion. |
| **T2 — Explicit depth bound** | Every traversal declares a `maxDepth`. On exceeding it the traversal **stops and reports** (`DepthLimitExceeded`); it never silently truncates. Default bounds are configuration, not magic numbers scattered in code. |
| **T3 — Iterative, not recursive** | Traversals are implemented with an **explicit work stack/queue**, not language recursion. This makes deep-but-acyclic graphs (G4/G5) safe against stack overflow, which a visited set alone does not prevent. |
| **T4 — Cycle is data, not an error** | Cycles are **normal** in C (recursion is legal). A detected cycle produces a `CycleDetected` observation on the result — it is **not** an exception and **not** a `Diagnostic` by default. Only a consumer for which a cycle is genuinely illegal (e.g. a `Typedef` alias chain, which must terminate) escalates it to a `Diagnostic`. |
| **T5 — Deterministic order** | Successors are visited in a **stable, sorted order** (by `EntityId`), never in hash-map or thread-completion order. Traversal output must be identical across runs and platforms — this is a **D1 (reproducibility)** obligation. |
| **T6 — Bounded result** | Every traversal declares a `maxNodes` budget. Exceeding it stops the walk and reports `NodeBudgetExceeded` — protecting the UI and the pipeline from pathological graphs. |

### Result shape (neutral, L0)
A traversal returns a **complete, honest** result — it never conflates "finished" with "gave up":

```
TraversalResult {
  visited      : ordered list<EntityId>     // deterministic (T5)
  backEdges    : list<(from, to)>           // cycles found (T4)
  outcome      : Completed
               | DepthLimitExceeded
               | NodeBudgetExceeded
               | Cancelled
  depthReached : int
  nodeCount    : int
}
```

A consumer that receives anything other than `Completed` **must** surface that fact (in the UI, the report, or a `Diagnostic`) rather than presenting a truncated graph as if it were whole.

---

## 3. Binding: which consumers are bound

Every existing consumer of a graph, without exception. No new modules are introduced; each simply *uses* the contract.

| Consumer (existing module) | Graph(s) it walks | Why the contract matters here |
|---|---|---|
| **Interface Analyzer** | G1, G2 | Call-graph slice for the stub boundary (already bounded in v1.0 — now uses the shared contract). Recursion in the UUT must not hang analysis. |
| **Semantic Resolver** | G3, G2 | Type interning & alias resolution: a self-referential struct must terminate; `Typedef` chains must be proven acyclic (escalates per T4). |
| **Stub Generator** | G1, G3 | Walks callees and type graphs to emit stubs; a recursive type must not blow the stack. |
| **Driver Generator** | G3 | Walks struct/union/array types to marshal values — the classic self-referential-struct stack overflow. |
| **Skeleton Generator** | G3 | Walks types to build input slots & boundary hints. |
| **Preprocessor** | G6 | Include-closure computation must terminate on mutually-including headers. |
| **Coverage Engine** | G4, G5 | Maps probes to statements & MC-DC condition atoms — deep expression nesting. |
| **Report Engine** | G1, G3, G4 | Renders call trees and type/struct diffs — the most likely place to hang on mutual recursion. |
| **AI Advisor** | G1, G3 (read-only) | Snapshot assembly must terminate and stay within budget before anything is sent to a provider. |
| **Project Database** | all | Impact analysis / incremental invalidation walks the reference & include graphs. |
| **Plugin Host (plugins)** | all | Plugins receive the traversal service by DI; they inherit the same guarantees. |

**Rule:** a module that needs to walk G1–G6 **injects the traversal service** (an L0 contract). It does not implement its own walk. This is enforceable by an architecture test.

---

## 4. Placement in the existing architecture (no new module)

The traversal service is an **L0 Contracts** capability with a shared implementation in the existing core — the same way `SourceSpan` or `EntityId` is shared. It:

- introduces **no new module** (it is a utility contract, like the DTOs),
- introduces **no new architectural concept** (it *constrains* existing consumers of existing graphs),
- is **compiler independent** (graphs are neutral IDM data — no Profile involvement),
- is **AI independent** (deterministic; AI merely consumes results),
- and is **injected by DI** at the single composition root, like every other capability.

```
        L0 Contracts:  IGraphTraversal (+ TraversalResult, TraversalOptions)
                                  │  injected by DI
   ┌──────────────┬───────────────┼────────────────┬───────────────┐
   ▼              ▼               ▼                ▼               ▼
Interface     Generators     Coverage/Report   Preprocessor    AI Advisor
Analyzer      (Stub/Driver/  Engine            (G6)            (read-only)
(G1,G2)        Skeleton)     (G4,G5,G1,G3)
               (G1,G3)
```

---

## 5. Enforcement

| Check | How |
|---|---|
| **No hand-rolled recursion over IDM graphs** | Architecture test: flag any method that recursively follows `CallSite`, `pointee`, `element`, `fields[].type`, `underlyingType`, `parent`/`children`, `operands`, or `Include.resolvedFile` without going through `IGraphTraversal`. |
| **Determinism (T5)** | The existing D1 double-run check covers traversal-derived output (call trees, snapshots, reports) — a non-deterministic successor order will surface as a hash mismatch. |
| **Cycle safety** | A **mandatory fixture corpus** in the golden-fixture suite: direct recursion, mutual recursion, self-referential struct, mutually-recursive structs, a `typedef` cycle (must raise a `Diagnostic`), and a mutually-including header pair. Every graph consumer runs against it. |
| **Budget honesty (T2/T6)** | Tests assert that a truncated traversal reports its outcome rather than returning a silently-partial graph. |

---

## 6. Worked example (the AR-08 scenario, now safe)

```c
struct node { struct node *next; };     /* G3: self-referential type */
void a(void){ b(); }                    /* G1: mutual recursion */
void b(void){ a(); }
```

- **Driver Generator** marshaling `struct node`: walks G3 with a visited set (T1) → sees `node` again via `next` → records a **back-edge** (T4), emits a pointer field rather than recursing → terminates.
- **Report Engine** rendering the call tree for `a`: walks G1 iteratively (T3) with a visited set → `a → b → a` is a back-edge → renders it as a recursion marker, not an infinite tree → `outcome = Completed`, `backEdges = [(b,a)]`.
- **Interface Analyzer** computing the stub boundary for `a`: bounded walk (T2) → recursion detected, not re-expanded → stub set is finite.

In v1.0 all three of these could hang or overflow. Under the contract they are correct, terminating, and deterministic.
