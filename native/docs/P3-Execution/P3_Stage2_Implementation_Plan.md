# P3 — Stage 2 Implementation Plan (Build Pipeline & Identity Execution)

**Planning only. No implementation code.** Architecture is frozen: **Product → Build Orchestrator →
Engine**, Product references **Core only**, the **Build Orchestrator owns** the Environment↔TestProject
identity association (D2), and the roadmap items (data-driven harness, CBT, rich stubs, groups/suites,
history, extra coverage) are **future** — Stage 2 must only avoid precluding them.

Stage 1 delivered the Orchestrator skeleton: compiler-profile registry, machine-local `resolve_profile`,
`CompilerConfiguration → BackendConfig` translation, and the CDI-CONFIG-0013 hardening. Stage 2 turns that
skeleton into a working **build → cache → execute-by-identity** pipeline.

---

## Grounding: what the Engine actually exposes (MEASURED)

Read before planning, because it determines the whole shape:

- **Generation.** `TestModel` renders a `TestProject` (its `cases`, `cuts`, `stub_sigs`) into a
  **single-file multi-test harness** whose `main(argc,argv)` runs **only test index N** when `argv[1]=N`,
  else all (`renderer.h`, confirmed earlier). The low-level `generation::HarnessGenerator` (M7) needs
  Semantic/Analysis models and is *not* the Stage-2 entry point; the **TestProject → renderer** path is.
- **Execution seam is FUSED and string-in.** `IExecutionBackend::run(const std::string& harness_source)`
  compiles **and** runs in one call; `BackendManager::execute(backend_id, harness, cfg, token)` states
  "the harness string is the whole payload" and "NEVER regenerates." `BackendCapabilities{build,execute,
  oracle,coverage}` are **descriptive flags**, not a build-then-run API. `ExecutionResult` returns parsed
  `total/passed`, logs, status — **no executable handle, no argv passthrough.**
- **Direct process primitive.** `proc.h::run_process_timeout(command_line, work_dir, out_path,
  timeout_ms, timed_out)` runs an arbitrary **exe + args** hidden, with per-child timeout — the primitive
  the backends themselves use internally.

**Consequence (the pivotal design fact):** `BackendManager::execute` alone **cannot** deliver the frozen
goals — it recompiles on every call and runs the whole harness (no subset, no persistent executable). To
get *one cached executable* + *dispatch by identity* + *run only TC004*, the **Orchestrator must own the
build-once/run-many path**: render the harness, **compile it once** to a cached exe using the Stage-1
resolved toolchain (`BackendConfig`) via `proc.h`, then **invoke that exe per identity** (`argv[1]=index`)
via `run_process_timeout`. `BackendManager::execute` is retained only as an optional **"run-all" / smoke
oracle**. This is composition of existing engine primitives — **no Engine change** — and is exactly the
"Orchestrator composes primitives" frozen decision.

---

## Deliverable 1 — Stage 2 roadmap (dependency-ordered)

All new code lives in **`BuildOrchestrator/` (`cdi::build`), outside Product**, depending on Product +
Engine (the P3 composition root). Nothing here persists to the Product document; every output is derived.

```
S2.1  Association & Generation-Input Assembly     ─┐
S2.2  Two-Axis Build Signature                    ─┼─►  S2.3  Harness Build (render + compile → Executable)
                                                    │           │
                                                    │           ▼
                                                    │     S2.4  Build Cache (keyed by S2.2 signature)
                                                    │           │
                                                    └────────►  S2.5  Identity Dispatch & Execution (build-once/run-many)
                                                                │
                                                                ▼
                                                          S2.6  Build/Run Facade + Result Aggregation
```

Order: **S2.1 ∥ S2.2 → S2.3 → S2.4 → S2.5 → S2.6.**

---

## Deliverable 2 — Milestone specifications + review

### S2.1 — Association & Generation-Input Assembly
- **Objective.** Resolve the Environment↔TestProject association (D2) and translate Product intent (unit
  **roles** + **stub_decisions**) into the engine's existing generation inputs — one render request per
  UUT.
- **Responsibilities.** (a) For an `Environment`, enumerate the `TestProject`s whose `source_unit` matches
  a `Unit.path` (the identity join). (b) Map **roles** (UUT vs stubbed dependent) and **stub_decisions**
  (SBF policy) onto the render request's stub configuration / CUT selection — *without changing
  generation*. (c) Attach the resolved `CompilerConfiguration`/coverage config context.
- **Inputs.** `product::TestEnvironment`; the set of `testmodel::TestProject` for its units (obtained/
  materialized by identity).
- **Outputs.** `cdi::build::RenderRequest[]` (one per UUT): the TestProject-to-render plus the applied
  role/stub translation. Pure data; deterministic.
- **Dependencies.** Product model (Core-only) + TestModel types. No compile, no filesystem.
- **Public interface (proposed).**
  `Result<std::vector<RenderRequest>> assemble_render_requests(const TestEnvironment&, std::span<const TestProject>);`
  `std::vector<TestProjectRef> associate(const TestEnvironment&, std::span<const TestProject>);` (identity join).
- **Data flow.** Environment + TestProjects → association by identity → per-UUT RenderRequest.
- **Error handling.** Unit with **no** matching TestProject → advisory (empty suite, not an error).
  TestProject referencing a `source_unit` **not** in the Environment → excluded + diagnostic. Ambiguous
  duplicate `source_unit` → build error (association must be 1:1).
- **Validation strategy.** Pure/deterministic function; assert stable association and that Product inputs
  are not mutated (const).
- **Unit tests.** join match/no-match/duplicate; role→stub mapping; stub_decisions→stub config; empty env;
  determinism (same inputs → identical requests); Product objects unmutated.
- **Integration tests.** Real SAS_ECU environment: association covers all UUTs; request count == UUT count.
- **Review.** Correctly scoped. This is the *only* place Product intent is translated to engine inputs —
  keep the mapping isolated here so a later richer-stub model (roadmap) adds fields without touching the
  pipeline. Preserves layering (data-only translation in the composition root). **Readiness flag:** the
  exact field-level mapping of roles/stub_decisions onto the render request must be confirmed against
  `renderer.h`/`TestProject` during implementation (see Deliverable 5).

### S2.2 — Two-Axis Build Signature
- **Objective.** Compute a deterministic cache key from the **code axis only** — the Environment
  definition (units, search list, compiler config, roles, **stub policy**) — **excluding test-case data**
  (inputs/oracle). Test data is tracked as a *separate* axis for result staleness, never in the build key.
- **Responsibilities.** Canonicalize + hash the code axis; expose a separate `data_fingerprint` for the
  test-data axis (used to decide *result* staleness, not *build* staleness).
- **Inputs.** `TestEnvironment` (definition) + resolved toolchain id/version (from Stage 1) + engine/
  generator version.
- **Outputs.** `BuildSignature{code_hash, toolchain_id, generator_version}` and a separate
  `DataFingerprint{per_testproject_hash}`.
- **Dependencies.** Stage 1 `ResolvedToolchain`; a Core hashing utility.
- **Public interface.** `BuildSignature compute_build_signature(const TestEnvironment&, const ResolvedToolchain&);`
  `DataFingerprint compute_data_fingerprint(std::span<const TestProject>);`
- **Data flow.** Definition → canonical form → hash. Deterministic, timestamp-free (matches D1 build
  determinism).
- **Error handling.** None intrinsic (pure); empty/invalid definition surfaces upstream (S2.1/Stage 1).
- **Validation strategy.** Determinism + sensitivity: any code-axis change flips `code_hash`; **any
  test-data-only change does NOT** flip `code_hash` (this is the D1 forward-compat guarantee, asserted as
  a test even though today's harness still rebuilds).
- **Unit tests.** identical inputs → identical hash; change a flag/role/unit → hash changes; change only a
  test's input value → `code_hash` unchanged, `data_fingerprint` changes; toolchain id change → hash
  changes.
- **Integration tests.** Two environments differing only in test data share a `code_hash` (proves the axis
  split).
- **Review.** Correctly scoped and load-bearing for the **data-driven-harness** future item: keying the
  cache on the code axis is the single decision that lets a future data-driven engine drop test data from
  the build without cache rework. Keep the two fingerprints separate structs so they can never be
  conflated.

### S2.3 — Harness Build (render + compile → Executable)
- **Objective.** Turn RenderRequests into a **compiled harness executable**, owned by the Orchestrator.
- **Responsibilities.** (a) Render each RenderRequest → harness source via the TestModel renderer.
  (b) Compile+link the harness to an exe using the Stage-1 `BackendConfig` (compiler path, flags, vcvars,
  working dir) via `proc.h::run_process_timeout`. (c) Produce a `BuildArtifact{exe_path, signature,
  dispatch_map, logs}`.
- **Inputs.** `RenderRequest[]` (S2.1); `BackendConfig` (Stage 1); `BuildSignature` (S2.2); a derived
  working directory.
- **Outputs.** `Result<BuildArtifact>`; on failure a `BuildFailure{stage: Render|Compile|Link, log}`.
- **Dependencies.** TestModel renderer; Stage 1 resolution; `proc.h`; Core FS/temp-dir util.
- **Public interface.** `Result<BuildArtifact> build_harness(std::span<const RenderRequest>, const BackendConfig&, const BuildSignature&, std::string_view work_dir);`
- **Data flow.** RenderRequest → harness source (string) → write to work_dir → compile command (from
  BackendConfig) → exe → BuildArtifact (with the identity→index **dispatch_map** captured from render
  order).
- **Error handling.** Render incomplete (`GeneratedHarness`-style `unsupported`) → BuildFailure(Render)
  with the unsupported list. Compiler missing → already a Stage-1 build error (0013). Non-zero compile
  exit → BuildFailure(Compile) with `compile_log`. Timeout → BuildFailure with timeout detail.
- **Validation strategy.** On the corpus: harness renders and **compiles** on the resolved toolchain
  (reuses the frozen "186/186 harnesses compile" property, now driven by the Orchestrator). Assert the
  dispatch_map matches render order.
- **Unit tests.** render→source non-empty; compile success path (host); compile failure surfaces log +
  stage; dispatch_map identity↔index correctness; determinism of the emitted source for a fixed request.
- **Integration tests.** Build a real UUT harness end-to-end on host-msvc **and** confirm the same source
  builds under tricore-gcc (matches the frozen dual-build evidence).
- **Review.** Correctly scoped, and the **pivotal milestone**: it owns the compile step *because the
  engine seam hides the exe*. Responsibility is placed correctly (build-direction composition root).
  **Hidden dependency:** the identity→index `dispatch_map` must be captured **here** (at render time) and
  never persisted — S2.5 depends on it. **Extension point to expose now:** wrap the compile step behind a
  small internal `IHarnessCompiler` so that if the Engine later exposes a real build→handle API (a natural
  companion to the data-driven-harness item), the Orchestrator swaps the implementation without touching
  S2.4/S2.5.

### S2.4 — Build Cache
- **Objective.** Reuse a `BuildArtifact` across runs; rebuild only when the **code-axis signature**
  changes.
- **Responsibilities.** Look up by `BuildSignature`; on miss, call S2.3 and store; invalidate on signature
  change; evict/cleanup derived artifacts. One executable per environment. **Never persisted** to the
  Product doc.
- **Inputs.** `BuildSignature`; a build thunk (S2.3).
- **Outputs.** `Result<const BuildArtifact&>` (cached or freshly built).
- **Dependencies.** S2.2, S2.3; a derived on-disk/in-memory store under the machine-local scratch/derived
  dir.
- **Public interface.** `Result<BuildArtifactHandle> get_or_build(const BuildSignature&, BuildThunk);`
  `void invalidate(const BuildSignature&);`
- **Data flow.** signature → {hit → artifact | miss → build → store → artifact}.
- **Error handling.** Corrupt/missing cached exe → treat as miss, rebuild. Build failure propagates (not
  cached as success).
- **Validation strategy.** Hit/miss correctness; a code-axis change forces rebuild; a **test-data-only**
  change is a cache **hit** (again proving the axis split, today plus post-data-driven).
- **Unit tests.** miss→build→hit; invalidate→miss; changed signature→rebuild; data-only change→hit;
  failure not cached.
- **Integration tests.** Build once, run many (S2.5) without recompiling; touch a flag → exactly one
  rebuild.
- **Review.** Correctly scoped. **Maintainability note:** cache location must be machine-local/derived and
  clearly outside persistence — enforce with the existing "Product → Core only" grep plus a "no cache
  types in Product" check. **Extension point:** the cache key is per-environment now; **CBT** (future)
  layers *test selection* on top of an unchanged cache — no cache redesign needed because selection is an
  execution concern (S2.5), not a build concern.

### S2.5 — Identity Dispatch & Execution (build-once / run-many)
- **Objective.** Run a chosen set of **test-case identities** against the cached executable, one isolated
  process per test — delivering "run only TC004," subset, or all, **without rebuilding**.
- **Responsibilities.** (a) Resolve each identity `(source_unit, cut, name)` → dispatch index via the
  artifact's `dispatch_map`. (b) Invoke the cached exe per test with `argv[1]=index` through
  `run_process_timeout` (reusing per-test WER-suppressed isolation). (c) Parse each run's
  `CDI_TESTS total/passed` into a per-identity `ExecOutcome`.
- **Inputs.** `BuildArtifact` (S2.4); a **selection** = set of identities (default = all); per-test
  timeout (from `BackendConfig`).
- **Outputs.** `std::vector<TestOutcome{identity, status, passed, log, duration_ms}>`.
- **Dependencies.** S2.4 artifact + dispatch_map; `proc.h`; the harness summary parser.
- **Public interface.** `Result<std::vector<TestOutcome>> run_selection(const BuildArtifact&, const Selection&, const BackendConfig&);`
  where `Selection` is an injectable identity set (`all()`, `one(id)`, `subset(ids)`).
- **Data flow.** identities → indices → N process invocations → parsed outcomes keyed by identity.
- **Error handling.** Unknown identity (not in dispatch_map) → per-identity error outcome, others still
  run. Nonzero exit/crash/timeout → mapped to `ExecStatus` per test (reusing the engine's enum semantics).
- **Validation strategy.** Subset correctness (run one → exactly one process, others untouched); identity
  addressing stable across rebuilds; results fold cleanly toward `TestCase.history` (the model already has
  the fields — Stage 2 returns outcomes; *persisting* history is a later/optional step, not Stage 2).
- **Unit tests.** run-all vs run-one process counts; unknown identity isolated; timeout→Timeout status;
  crash→Crash; index resolution matches dispatch_map.
- **Integration tests.** Build once, then run only TC004 with **no** recompile (assert the cache was a
  hit); run-all reproduces the corpus pass counts.
- **Review.** Correctly scoped and delivers the headline capability. **Key extension point:** `Selection`
  being an **injectable identity set** is exactly the seam **CBT** plugs into later (CBT computes the
  affected-identity set from a change + RDL dependency facts and hands it to `run_selection`) — no
  pipeline change. Likewise **Groups/Suites** are just named `Selection`s. **Parallel execution** (future)
  is an internal optimization of `run_selection` over the identity set — the signature already permits it.

### S2.6 — Build/Run Facade + Result Aggregation
- **Objective.** One coherent Orchestrator surface: `build(environment)` and `run(environment, selection)`,
  owning the D2 association and error surfacing.
- **Responsibilities.** Compose S2.1–S2.5; own the Environment↔TestProject association lifecycle
  (enumerate, and expose cascade points for delete/clone/bundle to the app layer); aggregate per-test
  outcomes into an environment-level `RunReport`; surface build vs execution errors distinctly.
- **Inputs.** `TestEnvironment` + its TestProjects; `Selection`.
- **Outputs.** `Result<RunReport{build_status, per_test outcomes, coverage-hook, logs}>`.
- **Dependencies.** All prior milestones; Stage 1 resolution.
- **Public interface.** `Result<BuildArtifactHandle> build(const TestEnvironment&, std::span<const TestProject>);`
  `Result<RunReport> run(const TestEnvironment&, std::span<const TestProject>, const Selection& = Selection::all());`
- **Data flow.** environment → S2.1 → S2.2 → S2.4(get_or_build→S2.3) → S2.5 → aggregate → RunReport.
- **Error handling.** Distinguish **BuildError** (config/render/compile — including 0013) from
  **ExecutionError** (per-test), never conflating them; a build error short-circuits execution.
- **Validation strategy.** End-to-end on a real environment: build→run-all→report; edit test data→run
  (today rebuilds; asserts result changes); run-subset after a build (cache hit).
- **Unit tests.** facade wires stages in order; build error blocks run; report aggregation correctness.
- **Integration tests.** Full SAS_ECU-style environment: build + run-all + subset + coverage hook present.
- **Review.** Correctly scoped as the composition root's public face. **Coupling check:** the facade
  depends on Product (Core-only) + Engine behind the S2.3 compiler seam and the S2.5 selection seam; it
  exposes **no Engine types** to the app/UI layer above it (only `cdi::build` result types) — preserving
  Product → Orchestrator → Engine. **Extension point:** `RunReport` carries a coverage hook now (empty),
  so M13 function/extra coverage and standards reports attach later without a signature change.

---

## Deliverable 3 — Risk analysis

**Technical**
- **R1 — Fused engine seam / hidden executable (highest).** `BackendManager::execute` recompiles and
  hides the exe, so it cannot back subset execution or a cache. *Mitigation:* Orchestrator-owned
  compile-once (S2.3, via `BackendConfig` + `proc.h`) + per-identity invocation (S2.5); keep
  `execute()` only as a run-all oracle. Isolate the compile behind `IHarnessCompiler` so a future engine
  build→handle API is a drop-in.
- **R2 — Signature correctness/determinism.** A missed input in `code_hash` → stale executable served.
  *Mitigation:* canonicalize the whole definition + toolchain id + generator version; timestamp-free;
  sensitivity tests for every code-axis field.
- **R3 — Identity↔index drift.** The harness index is generation-order; if addressing used the raw index
  it would break on regeneration. *Mitigation:* address by identity, recompute `dispatch_map` each build,
  never persist the index (already the frozen identity decision).

**Integration**
- **R4 — Role/stub → generation-input mapping.** The exact fields the renderer consumes must be confirmed
  (RDL2 was analysis-only). *Mitigation:* isolate in S2.1; readiness spike against `renderer.h` before
  wiring; if a needed input doesn't exist, that is an escalation (possible Engine gap), not a silent
  workaround.
- **R5 — Orchestrator↔many-engine-modules include/link coupling.** *Mitigation:* Orchestrator stays
  outside Product, depends on Product + Engine only; keep the Product→Core grep gate + a new
  "no Engine types above the facade" check.

**Maintainability**
- **R6 — Duplicating backend compile logic.** S2.3 re-expresses "invoke this toolchain," which the
  backends also do. *Mitigation:* single compile-command assembler reusing Stage-1 `BackendConfig`;
  document that a future engine build→handle API supersedes it (tracked as the R1 extension point).
- **R7 — Derived artifacts leaking into persistence.** *Mitigation:* cache lives in the machine-local
  derived dir; grep/CI check that no `cdi::build` cache/artifact type is referenced by Product.

**Performance**
- **R8 — One process per test at scale.** Hundreds of tests → hundreds of spawns. *Mitigation:* run-all
  uses a single harness invocation (no per-test spawn) for the common case; per-test isolation is used for
  subset/crash-isolation; `run_selection` is structured to allow future parallelism.
- **R9 — Rebuild churn.** *Mitigation:* the S2.2/S2.4 code-axis cache means edits to *other* environments
  or to *test data* don't rebuild this environment (fully realized once data-driven harness lands).

---

## Deliverable 4 — Extension-point review (future items must not need redesign)

| Future item | Where it attaches in Stage 2 | Redesign needed? |
|---|---|---|
| **Data-driven harness** (Critical, Engine) | S2.2 keys the cache on the **code axis only**; S2.3 compile sits behind `IHarnessCompiler`. When the engine feeds data at runtime, test data leaves the build with **no cache change** and the compiler seam swaps in. | **No** |
| **Change-Based Testing** (Critical) | S2.5 `run_selection` takes an **injectable identity set**; CBT computes affected identities from a change + RDL facts and passes them in. | **No** |
| **Rich SmartStubs** (High) | S2.1 is the single role/stub translation point; richer stub behaviour adds fields to the RenderRequest mapping. | **No** (S2.1 only; engine stub-render support separate) |
| **Coverage-targeted ATG / MC-DC** (High) | Feeds `TestProject.cases` upstream of S2.1; pipeline unchanged; `RunReport` coverage hook reports it. | **No** |
| **Function / extra coverage** (Medium) | Coverage kind flows as a pass-through to the engine instrumentor; `RunReport` coverage hook already present. | **No** |
| **Environment Groups / Test Suites** (Medium) | A group/suite is a named **`Selection`** over identities (S2.5) and/or a set of environments over the facade (S2.6). | **No** |
| **Cross-environment history** (Medium) | S2.5/S2.6 return outcomes with identity + (future) `run_id`; a Project-level store aggregates them later. | **No** |
| **Standards report templates** (Medium) | Consume `RunReport` + M16; additive above the facade. | **No** |

Every roadmap item attaches at an **existing seam** (code-axis cache key, `IHarnessCompiler`, injectable
`Selection`, S2.1 stub mapping, `RunReport` coverage hook). None requires reworking the pipeline.

---

## Deliverable 5 — Implementation readiness

**Ready to implement**, with two specification spikes to close *at the start of the milestone that needs
them* (neither is an architecture question; both are field-level confirmations against frozen engine
headers):

1. **S2.1 role/stub → render-input mapping (blocks S2.1 wiring, not design).** Confirm exactly which
   `TestProject`/renderer fields carry "this function is a stub" vs "this is the CUT," and map Product
   `role`/`stub_decisions` onto them. If a required input is absent, escalate as a possible Engine gap
   (do **not** modify the Engine or fabricate a workaround).
2. **S2.3 compile-command shape (blocks S2.3 wiring, not design).** Confirm the exact compile+link command
   for host-msvc (via `vcvars`) and tricore-gcc from `BackendConfig`, mirroring what the existing backends
   assemble — so the Orchestrator's `IHarnessCompiler` reproduces a known-good command.

Everything else — layering, ownership (D2), the build-once/run-many strategy, the two-axis signature,
identity dispatch, cache placement, error taxonomy, and every extension point — is **specified and frozen
by the reviews**. With the two spikes treated as the first task of S2.1 and S2.3 respectively, **the
architecture is implementation-ready.**

**Recommended first step on approval:** implement **S2.1 + S2.2** (pure, deterministic, no toolchain) to
lock the association, the render-input mapping, and the two-axis signature under unit tests, then proceed
to S2.3.

**Stop. Do not begin Stage 2 implementation until approved.**
