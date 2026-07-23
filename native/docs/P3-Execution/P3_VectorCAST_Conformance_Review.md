# P3 — VectorCAST Conformance Review

**Review only. No code; no Product/Engine changes.** Assumes our architecture *may be wrong* and does not
defend existing decisions. Every concept is compared against **documented** VectorCAST behaviour (sources
at the end), and each difference is classified: **Match**, **Intentional divergence**, **Deviation
(should change)**, or **Missing concept**. The goal is maximal VectorCAST alignment before Stage 2 freezes
build/executable/cache/ownership.

---

## Method

Grounded in Vector's product pages, user guides, and KnowledgeBase articles (cited). Where our behaviour
is set by the **frozen Engine** (harness generation/execution), that is stated explicitly, because the P3
constraint forbids Engine changes — but a constraint is *not* a justification, so such items are still
classified honestly (including "weaker").

**One distinction runs through the whole review:** VectorCAST's *object model* and its *execution
mechanism* are separate questions. Our **object model** must be frozen correctly before Stage 2; our
**execution mechanism** is the Engine's and is only partly in scope. A deviation in the mechanism is not
automatically a deviation in the model — and vice versa.

---

## Conformance matrix

| # | Concept | VectorCAST (documented) | Our architecture | Verdict |
|---|---|---|---|---|
| 1 | **Project / Workspace** | `.vcm` XML under source control + project dir with builds & **historical SQL DB**; groups many environments | none yet; Workspace rejected as domain object | **Missing (deferred parent)** |
| 2 | **Environment** | scope + config over source files; **owns its units *and* its test cases** (test data lives in the env dir); harness compiles+links to one executable | `product::TestEnvironment` = definition only; **does not own/reference test cases** | **Deviation (ownership) — change model before Stage 2** |
| 3 | **Translation Unit (UUT)** | a compilation unit (one C/C++ file); ≥1 per env | `Unit` (Product) ↔ `TestProject.source_unit` (Engine) | **Match** |
| 4 | **Function (subprogram)** | the tested subprogram; nodes for basis-path/ATG | `cut` coordinate; `stub_decisions` target functions | **Match** (coordinate, not owned object) |
| 5 | **Test Case** | input/expected **data** the driver replays; supports ranges & **iterations** (one case → many runs) | `testmodel::TestCase` (one concrete input set) | **Match on core; Missing ranges/iterations** |
| 6 | **Stub (SmartStub)** | auto-generated placeholders for dependents; behaviour set per test | env-level **policy** (`stub_decisions`) + per-test **behaviour** (`TestCase.stubs`) | **Match** (two-level) |
| 7 | **Harness generation** | Test Driver + UUTs + SmartStubs linked into one executable, generated **data-driven** | Engine renders driver+stubs; **test data compiled in** | **Model matches; mechanism deviates (see D1)** |
| 8 | **Build model** | per-environment build; incremental rebuild on code change | Orchestrator-derived per-environment build (P3) | **Match** |
| 9 | **Executable ownership** | one harness executable per environment (in env dir) | Orchestrator-derived cache, one per env | **Match** |
| 10 | **Execution model** | replays test-case data files against the built harness; **no recompile on data change** (except stdout-only mode) | runs harness, dispatch per-index; **data change ⇒ recompile** | **Deviation (mechanism, weaker) — D1** |
| 11 | **Incremental build** | detects code changes, rebuilds env, runs **only affected** tests | derived rebuild + per-identity selection (planned) | **Match (model)** |
| 12 | **Test execution behaviour** | run one / unit / all; rerun modified data without rebuild | run one / subset / all by identity; rerun modified data **needs rebuild** | **Partial — D1** |
| 13 | **Coverage model** | Statement, Branch, **MC/DC, Function, Function-Call**, combinations; per-run or aggregate | M13: Statement/Branch/Decision/Condition/MC-DC; per-test + M16 aggregate | **Match minus Function & Function-Call kinds — D3** |
| 14 | **Execution history** | **SQL historical DB** at project level, across environments | `ExecutionRecord history[]` + `run_id` per test | **Match (model); cross-env aggregation tied to Project (#1)** |
| 15 | **Regression execution** | regression script regenerates env; runs affected tests, compares to baseline | derived rebuild + golden/oracle baselines (M11) | **Match** |
| 16 | **Test grouping** | Test Suites (Enterprise), **many-to-many** | tags/`category`/`requirement_ids` + M15 selection | **Match** (selection, not ownership) |
| 17 | **Environment grouping** | Environment Groups, **many-to-many** | (tied to Project #1) | **Missing (deferred with Project)** |
| 18 | **Build cache** | env dir holds built harness; reused until code changes | Orchestrator cache keyed by build signature | **Match** |
| 19 | **Compiler configuration** | single **`CCAST_.CFG`** (compiler template + search dirs + options), machine/project-local | portable `CompilerConfiguration` (profile+flags) in Product + machine-local **resolution** in Orchestrator | **Intentional divergence (stronger portability)** |
| 20 | **Generated artifacts** | driver/stub/harness sources + data files in env dir; derived | Engine-generated harness; derived, never persisted | **Match** |
| 21 | **Persistent data model** | `.vcm` (project) + `.env`/env dir (definition + test data) + SQL DB | Product `TestEnvironment` JSON + Engine `TestProject` JSON (two roots, unlinked) | **Deviation (unlinked roots) — D2** |
| 22 | **Reporting model** | management/full/aggregate/standards reports | M16 reporting: traceability matrix + certification report | **Match (core)** |
| 23 | **User workflow** | create env → build → insert tests (manual/ATG/basis) → execute → coverage → report | create env (P0) → configure (P1/P2) → build (P3) → generate/execute → report (M16) | **Match** |
| 24 | **Object ownership** | Environment owns tests; Project owns environments | Environment ⟂ tests (unlinked); no Project | **Deviation — D2 / Missing #1** |
| 25 | **Object lifetime** | definition + test data persistent; harness/coverage derived | intent persistent; build/exec/coverage derived | **Match** |

---

## Deviations that matter (full write-ups)

### D1 — Data-driven harness vs compile-time harness *(mechanism; architecturally weaker; Engine-owned)*
- **VectorCAST:** the harness is generated **data-driven**. Test-case inputs/expected are stored as
  **data files** the harness reads at run time (stdin `VCAST_STDIN.DAT`, or file I/O). Modifying a test
  case's data and re-running requires **no recompile/relink** (documented; the sole exception is
  "stdout-only" mode). This is what makes "modify TC004, run only TC004, no rebuild" a first-class op.
- **Ours:** `renderer.cpp::render_test` emits each test's inputs/expected **as C source** into the
  harness. A data change changes the harness source ⇒ re-render + recompile.
- **Why they differ:** an Engine implementation choice (compile-time test rendering), not a domain-model
  choice.
- **Should it change?** **Yes on the merits — this is genuinely weaker than VectorCAST.** But the fix is a
  **data-driven harness in the Engine**, which the P3 constraints forbid touching. So: **flag now, fix in
  a future Engine milestone; do not pretend parity exists.**
- **Impact of changing now:** out of scope (Engine change) — not available in P3.
- **Impact of leaving it:** we can deliver *subset execution* (run only TC004) but **not**
  *modify-data-without-rebuild* until the Engine changes. Acceptable **iff** the frozen model does not
  bake the compile-time assumption in — which it does not (our TestCase data is already a separate object
  from the Environment; see D2). **Action before Stage 2:** derive the build signature from the *code*
  axis (Environment definition) and keep *test-case data* as a distinct input, so a later data-driven
  Engine harness drops the data axis from the cache key with **no cache/Orchestrator rework**.

### D2 — Environment ownership of test cases *(domain-model deviation; should change before Stage 2)*
- **VectorCAST:** the **Environment owns its test cases** — units and their test data live together in the
  environment; a test case is attributed to `unit → subprogram`. One root owns the whole testable slice.
- **Ours:** two **unlinked** persisted roots — `product::TestEnvironment` (definition, no tests) and
  `testmodel::TestProject` per TU (the tests). Nothing persisted connects them.
- **Why they differ:** historical layering — the Engine's M10 TestProject predates the Product
  environment (P0). Not a deliberate model decision.
- **Should it change?** **Yes — align to VectorCAST: the Environment must own (reference) its test
  projects.** This does **not** require merging the models or an Engine change; it requires the Product/
  Orchestrator to formalize the ownership edge **Environment → TestProject** keyed by TU identity
  (`Unit.path` ↔ `source_unit`) and test-case identity `(source_unit, cut, name)`.
- **Impact of changing now:** small — a modeling/relationship decision recorded before Stage 2 freezes
  ownership; no code, no Product/Engine change required to *decide* it.
- **Impact of leaving it:** Stage 2 would freeze an ownership model where the Environment does not own its
  tests, so build↔test-case association, regression scope, and "run this environment's failing tests"
  would each invent ad-hoc joins — the exact fragmentation VectorCAST avoids by making the Environment the
  owning root. **Change before Stage 2.**

### D3 — Coverage kinds: Function & Function-Call coverage absent *(minor deviation)*
- **VectorCAST:** Statement, Branch, **MC/DC, Function, Function-Call**, and combinations.
- **Ours:** `coverage_config.h` offers None/Statement/Branch/Decision/Condition/MC-DC (+ two combos). No
  **Function** or **Function-Call** coverage kind.
- **Why they differ:** M13 focused on statement/branch/decision/condition/MC-DC; function-level metrics
  were not modeled.
- **Should it change?** **Not before Stage 2.** Coverage *kind* is a Product string domain
  (forward-compatible by design) and the measurement is an Engine capability. Adding the kinds later is
  additive and needs Engine coverage support. **Document as a known gap; defer.**
- **Impact now vs later:** none now (Stage 2 is build/exec, not coverage kinds); later addition is additive
  (new valid strings), so leaving it costs nothing structural.

### D4 — Range / iteration test cases absent *(minor model gap)*
- **VectorCAST:** a single test case may carry **ranges** and **iterations** — one authored case expands to
  many executions (parameterized).
- **Ours:** a `TestCase` is one concrete input set; "many executions" = many test cases (M14 expansion
  generates them).
- **Why they differ:** we expand at generation time into discrete cases rather than modeling a
  parameterized case.
- **Should it change?** **No structural change now.** Our discrete-case model is not *weaker* for
  execution/traceability (each execution is an addressable, traceable case); it differs in *authoring
  ergonomics*. Classify **implementation-specific**; revisit only if range-authoring becomes a product
  requirement. Not a Stage-2 concern.

---

## Intentional divergences (keep)

- **Compiler configuration (concept #19).** VectorCAST's `CCAST_.CFG` bundles compiler template + paths +
  options as one machine/project-local file. We deliberately **split portable intent** (`profile`, flags —
  persisted, checked in) from **machine-local resolution** (toolchain path discovered by the Orchestrator,
  never persisted). This is **stronger for portability** (a checked-in environment builds on any machine
  without editing paths) and already validated in P2/P3 Stage 1. **Keep — a deliberate improvement.**
- **Grouping as selection (concepts #16/#17).** VectorCAST's Groups/Suites are **many-to-many**; we model
  grouping as tag/requirement selections rather than owning containers. Many-to-many *cannot* be ownership,
  so this matches VectorCAST's semantics while keeping single ownership of the test case. **Keep.**

---

## Missing concepts (present in VectorCAST, absent in ours)

1. **Project + cross-environment historical DB (#1, #14, #17).** VectorCAST groups environments under a
   source-controlled Project and stores execution history in a project-level SQL DB, enabling
   cross-environment regression/CI and Environment Groups/Suites. We have **per-test** history but **no
   Project root** and no cross-environment aggregation. **Deferred, not weak:** additive, hangs *above*
   Environment, and is not needed for P3. Reserve it; build when multi-environment CI is implemented.
2. **Data-driven test I/O (D1).** The mechanism that lets VectorCAST rerun modified data without a rebuild.
   **Engine gap; future Engine milestone.**
3. **Function / Function-Call coverage (D3).** Additive coverage kinds; defer.
4. **Range / iteration test cases (D4).** Authoring convenience; implementation-specific; defer.

---

## Deliverables

### 1. Concepts that already match VectorCAST
Translation Unit (#3), Function coordinate (#4), Test Case core (#5), two-level Stub model (#6), harness
composition (#7 model), per-environment build (#8), executable ownership (#9), incremental-build *model*
(#11), coverage core kinds (#13 core), history *model* (#14), regression (#15), test grouping semantics
(#16), build cache (#18), generated-artifact derivation (#20), reporting core (#22), workflow (#23),
object lifetime (#25). **Our object model is broadly VectorCAST-shaped.**

### 2. Concepts that intentionally differ (and why)
- **Compiler config split** (portable intent vs machine-local resolution) — stronger portability; keep.
- **Grouping as selection** (vs container) — matches VectorCAST's many-to-many semantics without breaking
  single ownership; keep.
- **Discrete vs parameterized test cases** (D4) — implementation-specific; no execution/traceability loss.

### 3. Concepts that should change before Stage 2
- **D2 — Environment must own (reference) its test cases.** Formalize `Environment → TestProject`
  (TU-identity join; stable `(source_unit, cut, name)` case identity). *Model decision, no code/Engine
  change.* **This is the one true domain-model deviation, and Stage 2 freezes ownership — so decide it
  now.**
- **D1 (model-side only) — keep the code axis and the test-data axis separate in the Stage-2 build
  signature/cache key**, so the future data-driven Engine harness needs no cache rework. *Model decision,
  in scope.*

### 4. Missing concepts present in VectorCAST but absent here
- **Project + cross-environment history DB** (deferred parent; additive).
- **Data-driven harness execution** (Engine; the D1 mechanism; future milestone).
- **Function / Function-Call coverage** (additive kinds; defer).
- **Range / iteration test cases** (authoring convenience; defer).

### 5. Final recommendation
**Not yet frozen — one domain-model change is required first.** Our object model is substantially
VectorCAST-aligned, and the biggest behavioural gap (D1, data-driven execution) is an **Engine mechanism**
that our **model already accommodates** (TestCase data is a separate object from the Environment) and that
is correctly out of P3 scope. The genuine architectural deviation is **D2: the Environment does not own
its test cases.** VectorCAST's Environment is the owning root of units *and* tests; ours splits them into
unlinked roots. Because Stage 2 freezes ownership, build-signature scope, and the executable↔test-case
relationship, **D2 must be resolved (as a modeling decision) before Stage 2**, together with the D1
model-side split (separate code vs test-data axes in the build signature).

With **D2 formalized and the D1 axis-split adopted** — both modeling decisions, neither requiring Product
or Engine code — the architecture can be considered **VectorCAST-aligned and ready to freeze** for Stage 2.
The deferred items (Project/history DB, data-driven Engine harness, function coverage, range test cases)
are **additive** and do not block Stage 2.

**Do not proceed to Stage 2.** Awaiting approval of D2 + the D1 model-side split.

---

## Sources

- VectorCAST/C++ (harness = UUTs + Test Driver + SmartStubs; data-driven test editor avoids recompiling on
  data change): https://www.vector.com/int/en/products/products-a-z/software/vectorcast/vectorcast-c/
- KB — Test Harness Input/Output Methods (test data in files / `VCAST_STDIN.DAT`; no compile/link/reflash
  between test cases in stdin/stdout mode):
  https://support.vector.com/kb/?id=kb_article_view&sysparm_article=KB0013585
- KB — Test Case Iterations / parameterized cases executed several times:
  https://support.vector.com/kb?id=kb_article_view&sysparm_article=KB0011583
- VectorCAST/QA (incremental rebuild detects code changes, runs only affected tests):
  https://www.vector.com/int/en/products/products-a-z/software/vectorcast/vectorcast-qa/
- VectorCAST Enterprise Testing User Guide (`.vcm` XML under SCM, project dir + historical SQL DB;
  Environment Groups & Test Suites many-to-many):
  https://cdn.vector.com/cms/content/products/VectorCAST/Docs/User_Guides/vcast_enterprise.pdf
- Configuring Source and Include Paths / `CCAST_.CFG` compiler configuration:
  https://cdn.vector.com/cms/content/know-how/_application-notes/AN-ACT-1-009-VectorCAST_Configuring_Source_and_Include_Paths.pdf
- VectorCAST/Cover (Statement/Branch/MC-DC/Function/Function-Call coverage; instrumentation):
  https://manualzz.com/doc/28532580/compiling-the-instrumented-source-files
