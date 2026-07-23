# CanDoIt — Engine Responsibilities & Subsystem Boundaries

**Tasks 1 & 5.** The engine subsystems now considered **stable/frozen**, each as a reusable service with
one responsibility, declared inputs, and declared outputs — and the ownership map that keeps them from
overlapping. Reference: *Canonical Architecture.md*.

**Freeze meaning (Task 1).** "Frozen" = the subsystem's contract (its inputs and outputs) is stable and
the product layer may depend on it. Internal improvement is still allowed; contract change is an explicit
decision. The engine is not to be redesigned for the product work.

---

## 1. Frozen engine subsystems (Task 1)

Each is a **pure service**: a function of its inputs that owns **no user intent** and **no persistence**.

| Subsystem (module) | Responsibility (one sentence) | Inputs | Outputs |
|---|---|---|---|
| **Frontend** (`native/Frontend`) | Lex, preprocess (compiler-driven, consumes `.i`), and parse C into an AST. | preprocessed translation unit + compiler profile | AST / token & parse model |
| **Semantic** (`native/Semantic`) | Resolve symbols, scopes, and types over the AST. | AST | symbol table, scope tree, type/resolution model |
| **Analysis** (`native/Analysis`) | Compute program facts: call graph, CFG, global read/write, indirect calls, reachability, external classification. | semantic model + unit set + search list | call graph, CFG, global R/W, external classification |
| **Dependency / Closure** (`native/TestModel`: RDL1) | Turn call-graph facts into a transitive, deterministic implementation closure per TU. | exported analysis facts (DEF/REF) | dependency closure + per-edge explanation |
| **Linkage Policy** (`native/TestModel`: RDL2) | *Propose* a real-vs-stub TU set (analysis-only; does not affect the build). | dependency facts + entry TU | proposed LinkagePlan + measured stub impact |
| **Knowledge Extraction** (`native/Environment`: EK1) | Derive a constructor/API-role index from signatures and typedefs. | signature inventory + hints | constructor index / API roles |
| **Fixture Generation** (`native/Environment`: FB1) | Build fixtures (object construction/teardown) for a CUT's parameters. | environment model + constructor index | fixtures injected into generation |
| **Strategy** (`native/Strategy`) | Produce test *plans* (how-to-test: boundaries, switches, nulls, enums, oracle classification). | analysis + CUT | test plans + requirements |
| **Test Generation** (`native/TestGen`) | Turn test plans into compilable, runnable multi-test harness content. | test plans | executable test definitions |
| **Generation** (`native/Generation`) | Emit the harness: driver + stubs + compat + runtime, deterministically. | environment definition (units, stub decisions, coverage) + engine facts | harness sources (compile-ready) |
| **Execution** (`native/Execution`, M17) | Build and run the harness on a selected backend; process/timeout isolation. | harness + execution config | build status + per-test results |
| **Coverage** (`native/Coverage`, M13) | Instrument source and record statement/branch/decision/condition coverage. | source + coverage config | instrumented source + coverage data |
| **Oracle / Verification** (`native/TestModel`, M11) | Decide correctness: golden/user/spec oracles, regression vs correctness, history. | results + oracle spec | verdicts + regression status |
| **Test Model** (`native/TestModel`, M10) | Canonical, versioned TestCase persistence + migration; render model→C. | test cases | persisted/migrated test model; rendered harness |
| **Expansion / Selection** (`native/Expansion` M14, `native/Selection` M15) | Close coverage gaps (expansion) and minimize while preserving invariants (selection). | tests + coverage | expanded / minimized test set |
| **Reporting** (`native/Reporting`, M16) | Produce traceability matrices and certification/coverage reports (pure consumer). | results + coverage + requirements | reports / evidence |
| **Engine ABI** (`native/Engine`, `EngineCli`) | Expose engine facts and operations across a frozen flat C ABI. | project/root + queries | ABI-typed facts (functions, callees, deps, harness) |

**Contract note.** Each row's Inputs/Outputs *is* the frozen contract. The product layer binds to these
columns only — never to a subsystem's internals (Risk R5).

## 2. Responsibility ownership map (Task 5 — no overlaps)

One responsibility, one owner. This is the anti-overlap contract.

| Responsibility | Owner | Explicitly NOT the owner |
|---|---|---|
| Discover dependencies / compute facts | **Analysis** (+ Dependency/Closure) | Environment, Generation, UI |
| Compute the transitive closure | **Dependency/Closure (RDL1)** | Environment, Generation |
| *Propose* a real/stub default | **Linkage Policy (RDL2)** | Environment (it *stores* the decision, doesn't compute it) |
| **Store** isolation decisions | **TestEnvironment / StubConfiguration** (product) | Analysis, Policy, Generation |
| Store all user intent (compiler, search list, roles, coverage, execution) | **TestEnvironment** (product) | every engine subsystem |
| Consume decisions → emit harness | **Generation** | Analysis (no decisions), Execution |
| Build & run generated artifacts | **Execution** | Generation, Reporting |
| Instrument & record coverage | **Coverage** | Execution (runs it, doesn't define it), Reporting |
| Decide correctness | **Oracle** | Reporting, Execution |
| Persist/version/migrate test cases | **Test Model (M10)** | Generation, Reporting |
| Present results & evidence | **Reporting** | Execution, Oracle |
| Group/orchestrate environments | **TestProject** (product) | any single Environment, any engine subsystem |

**The three sentences that define the split (Task 5, canonical form):**
1. **Analysis discovers; it never decides.** It produces facts and a closure; it does not choose what to
   stub.
2. **Environment decides; it never computes or generates.** It stores roles and stub decisions (seeded by
   the policy's proposal) and owns all user intent.
3. **Generation consumes; it never decides or runs.** It turns the stored definition + facts into a
   harness. Execution runs it; Coverage measures it; Oracle judges it; Reporting presents it — each
   strictly downstream of the last.

## 3. Data-flow contract (how the frozen services compose)

```
Product definition ─┐
                    ▼
  SearchList+Units ─► Analysis ─► DependencyGraph/Closure ─► (policy proposes) ─► StubConfiguration*
                                                                                   │  (*owned by product)
  full definition (compiler, units, stub decisions, coverage) ─► Generation ─► Harness
                    Harness + ExecutionConfig ─► Execution ─► Results
                    Source + CoverageConfig ─► Coverage ─► CoverageData
                    Results ─► Oracle ─► Verdicts
                    Results + CoverageData + Requirements ─► Reporting ─► Evidence
```

Every `─►` is a frozen input→output contract. No stage writes back to an earlier stage; no stage reaches
inside another. The product layer supplies the definition at the top and reads evidence at the bottom.

## 4. What "frozen" forbids

- The product work must **not** modify a subsystem's contract to fit the Environment object; it adapts to
  the existing Inputs/Outputs.
- Generation must **not** grow decision logic (isolation choices) — those belong to StubConfiguration.
- Analysis must **not** grow persistence — its outputs are Derived, recomputed, never stored as truth.
- The UI must **not** import analysis internals — it consumes ABI/service outputs only.

These prohibitions are the enforceable form of the ownership map and are echoed as risks R3/R4/R5 in
*Architecture Risks.md*.
