# Stage 3 — Architecture & Roadmap (foundation for ADR-029)

**Design only. No code, no implementation.** Re-evaluates the deferred capabilities against the
**implemented** Stage 2 (the source of truth), not the original roadmap. Stage 2 is complete (gate
4159/0, ADR-028 unchanged, 0 design changes, 0 debt); the Build Orchestrator (`cdi::build`) exists as a
header-only composition root that turns a Product `TestEnvironment` + TestProjects into a cached
build-once / execute-by-identity pipeline.

**The decisive re-evaluation fact:** the Build Orchestrator is entirely **internal** — only NativeTests
call it. Nothing an engineer does today reaches it. So the highest-value Stage 3 work is not the flashiest
deferred feature; it is **exposing the finished engine to the product**, and then **making runs fast and
informative** — all achievable by *composition on the frozen Engine*. Two deferred items (Rich SmartStubs,
Data-driven Harness) instead require **modifying the frozen Engine**, which re-opens a freeze and carries a
different class of risk. That split — *compose-on-frozen-engine* vs *change-the-engine* — is the spine of
this roadmap.

---

## 1. Priority matrix (re-ranked against the implemented system)

Scores: 1 (low) – 5 (high). "Leverage" = how much of Stage 2 it reuses unchanged.

| Deferred capability | Eng value | User value | Complexity | Arch risk | Engine change? | Depends on | **Priority** |
|---|---|---|---|---|---|---|---|
| **Product-facing API** | 5 | **5 (unblocks everything)** | 3 | 2 | No | facade (done) | **CRITICAL — 1st** |
| **History persistence** | 4 | 4 | 3 | 2 | No | Product API | **HIGH** |
| **Change-Based Testing** | 5 | 4 | 3 | 2 | No | Product API + RDL facts (exist) | **HIGH** |
| **Multi-environment (Project)** | 3 | 4 | 3 | 1 | No | Product API + history | **MEDIUM** |
| **Rich SmartStubs** | 4 | 4 | **5** | **4** | **YES (generation)** | S2.1 seam + engine input | **MEDIUM (gated)** |
| **Data-driven Harness** | 5 | 5 | **5** | **4** | **YES (generation/exec)** | two-axis seam (ready) | **MEDIUM-HIGH (gated)** |
| **Cache eviction/persistence** | 2 | 1 | 2 | 1 | No | none | **LOW (not a milestone)** |

**Reading the matrix:**
- **Product-facing API is the gate to all user value** — every other capability is invisible without it.
  It is pure composition on the completed facade.
- **History and CBT are the highest-value follow-ons** and need **no engine change** — they compose the
  frozen primitives (RunReport outcomes; injectable Selection + existing RDL dependency facts).
- **Rich SmartStubs and Data-driven Harness are the two engine-change items.** Their *user* value is high,
  but they re-open the Engine freeze (compiler-driven-frontend v1 / ADR-017) and so belong in a separate,
  gated wave with their own ADRs — not interleaved with the composition work.
- **Cache eviction is internal and low-value now** → not a Stage-3 milestone; revisit only on a measured
  session-build-time bottleneck.

---

## 2. Stage 3 milestones (user-visible capabilities)

Each milestone is a capability an engineer can *see*, not internal plumbing. All Wave-A milestones are
composition on the **unchanged** Engine.

### M1 — Run Tests from the Product *(Public Build/Run API)*
- **Objective.** Expose build+run to the application (WinForms / ABI facade M18A) so an engineer selects an
  environment and runs its tests from the product.
- **User value.** Turns the entire completed engine from invisible into usable. THE unlock.
- **Architecture.** A thin **Product API layer OUTSIDE Product** (like the Orchestrator), sitting *above*
  `build_facade.h`: app/ABI → `cdi::build` Public API → `run_environment`. Introduce
  **BuildOrchestrator as a compiled static library** here (see §6, decision #1) so the ABI/managed layer
  links a stable seam.
- **Public APIs.** A session object owning the `BuildCache` + resolved toolchain; `build(env, projects)`
  and `run(env, projects, selection)` returning `EnvironmentBuildResult` / `RunReport`; async with
  progress + cancellation (see §4).
- **Dependencies.** The completed facade (done). Extends the M18A ABI facade.
- **Acceptance.** From the app, create/open an environment → build → run all → see per-test pass/fail;
  BuildError surfaces as a structured failure; cancellation stops a run.
- **Effort.** Medium (API surface + ABI binding + the static-lib extraction).
- **Risks.** ABI stability; async/threading across the flat C boundary; keeping Product → Core only.

### M2 — Test Run History *(History persistence)*
- **Objective.** Persist run results so engineers see pass/fail history, trends, and "what changed since
  last run."
- **User value.** Regression baselines, flakiness visibility, certification evidence over time.
- **Architecture.** A **derived run-store** (keyed by `run_id`) that records `RunReport` outcomes. History
  is **derived, not Product intent** — it does not go into the `TestEnvironment`. The M10/M11 model already
  reserves `ExecutionRecord history[]` + `run_id`; M2 decides the store shape (a run-store vs folding into
  the persisted TestProject) in design.
- **Public APIs.** `record_run(RunReport) → run_id`; `history(identity) → [ExecutionRecord]`;
  `runs() → [RunSummary]`.
- **Dependencies.** M1 (to produce runs). Reuses the frozen model's history fields.
- **Acceptance.** Two runs of an environment produce two history entries per test; a fail after a pass is
  visible as a regression; history survives session restart.
- **Effort.** Medium. **Risks.** Storage location/format; keeping derived data out of Product intent.

### M3 — Change-Based Testing *(run only affected tests)*
- **Objective.** On a code change, run only the tests affected by it.
- **User value.** Fast per-change feedback; large CI time savings — the VectorCAST CBT parity item.
- **Architecture.** Compose **existing RDL dependency facts** (RDL1 closure / RDL2 facts) with a change set
  (changed units/functions) to compute the affected `TestIdentity` set → an injectable `Selection` → the
  existing dispatch. **No engine change; no execution change.**
- **Public APIs.** `affected_selection(env, projects, change_set) → Selection`; run via M1 with that
  Selection.
- **Dependencies.** M1 (to run); RDL facts (exist); a change source (changed-file list / git diff — a
  small adapter). Benefits from M2 (baselines).
- **Acceptance.** Changing one unit runs only the tests reaching it; unaffected tests are skipped;
  correctness identical to a full run on the affected subset.
- **Effort.** Medium. **Risks.** Change-impact precision (over/under-selection); mapping a change set to
  RDL facts.

### M4 — Multi-Environment / Project Orchestration
- **Objective.** Group environments into a Project; run a suite across many environments; aggregate
  results.
- **User value.** Scale (hundreds of files → many environments); "run the safety suite"; CI dashboards.
- **Architecture.** A **Project layer ABOVE the facade** that holds a set of environments and runs
  `run_environment` across them, aggregating `RunReport`s. Groups/Suites modeled as **selections**
  (many-to-many membership), never owners (per the VectorCAST conformance finding).
- **Public APIs.** `Project{environments[]}`; `run_project(project, selection) → [RunReport]`;
  group/suite = named identity/environment selections.
- **Dependencies.** M1 + M2 (cross-env history/trends).
- **Acceptance.** A project with N environments builds/runs all; a named suite runs its subset; results
  aggregate.
- **Effort.** Medium. **Risks.** Cross-environment cache/work-dir isolation; parallelism (future).

### M5 — Rich SmartStubs *(ENGINE CHANGE — gated, ADR-030)*
- **Objective.** Honor per-function stub overrides (force-real / force-stub, return sequences,
  per-parameter returns, call-order/count) — closing the known engine gap.
- **User value.** Test stateful/interaction-heavy code without user-code workarounds.
- **Architecture.** The **Orchestrator seam already exists** (S2.1 emits `StubOverrideNotice` for
  unsupported overrides). M5 adds the **Engine generation input** that consumes a per-function stub policy
  (`TestProjectBuilder`/`render_suite`), so notices become applied behaviour. **This modifies the frozen
  Engine → its own ADR-030, full engine regression, byte-identity re-validation.**
- **Public APIs.** No new Orchestrator surface (stub policy already flows from Product `stub_decisions`);
  the change is engine-internal generation.
- **Dependencies.** Engine-change ADR. Orchestrator side ready.
- **Acceptance.** A `stub_decisions` override that today produces a `StubOverrideNotice` instead applies;
  the notice disappears; existing harnesses stay byte-identical when no override is set.
- **Effort.** High (engine generation). **Risks.** Re-opening the Engine freeze; stub-rendering complexity;
  regression of the 186-harness corpus.

### M6 — Data-driven Harness *(ENGINE CHANGE — gated, ADR-031)*
- **Objective.** Edit a test's data and re-run **without rebuilding** — the biggest inner-loop productivity
  lever and the last VectorCAST parity gap.
- **User value.** Sub-second author→run loop; on target, no reflash per data edit.
- **Architecture.** Engine harness generation emits a **data-driven** harness that reads inputs/expected at
  runtime (file/stdin) instead of compiling them in. **The Orchestrator is already positioned:** the
  two-axis `BuildSignature` keys the cache on the code axis only, so a data edit already does not change
  the build signature — once the engine stops compiling data in, the cache serves the existing exe and only
  the *data* is re-fed. **Modifies the frozen Engine → ADR-031, full engine regression.**
- **Public APIs.** Execution gains a "data payload" path (data → exe at run time) behind the existing
  dispatch; `run_selection` grows a data-injection step, not a rebuild.
- **Dependencies.** Engine-change ADR. Two-axis seam ready (Stage 2). Complements M3 (CBT) and M2.
- **Acceptance.** Editing a test's inputs and re-running produces new results with **zero recompilation**
  (cache hit); the code-build signature is unchanged by the edit.
- **Effort.** High (engine generation + execution). **Risks.** Re-opening the Engine freeze; the largest
  generation change; oracle/coverage interplay with runtime data.

---

## 3. Dependency graph

```
                       ┌──────────────────────────── WAVE A (compose on FROZEN engine) ────────────────────────────┐
   (completed facade) ─► M1 Public Build/Run API ─┬─► M2 Test Run History ─┐
                          (+ BuildOrchestrator lib)│                        ├─► M4 Multi-Environment / Project
                                                   ├─► M3 Change-Based Testing (RDL facts + change set) ─┘
                                                   │        ▲
                                                   │        └── benefits from M2 baselines
                                                   └────────────────────────────────────────────────────┘

                       ┌──────────────────────── WAVE B (ENGINE CHANGE — gated, own ADRs) ────────────────────────┐
   (frozen Engine) ─────► M5 Rich SmartStubs  [ADR-030]     (Orchestrator seam ready; engine generation input)
                     └──► M6 Data-driven Harness [ADR-031]  (two-axis seam ready; complements M3, M2)
                       └──────────────────────────────────────────────────────────────────────────────────────────┘

   Not a milestone: cache eviction/persistence — opportunistic, on a measured build-time bottleneck.
```
**M1 unblocks everything user-visible.** M2 feeds M3 (baselines) and M4 (trends). M5/M6 are independent,
engine-change, and gated — they can proceed in parallel to Wave A but must not block it.

---

## 4. Public API proposal (Product-facing)

The Orchestrator is internal today. The Product API is a **new thin layer OUTSIDE Product**, above
`build_facade.h`, consumed by the app via the M18A ABI facade. It preserves `Product → Core only` (the API
layer, like the Orchestrator, is the thing that depends on both Product and Engine).

- **Surface.** A **`BuildSession`** owns the `BuildCache` + resolved toolchain for a working session:
  - `build(environment, projects) → EnvironmentBuildResult`
  - `run(environment, projects, selection = all) → RunReport`
  - `resolve_toolchain(profile) → ResolvedToolchain` (Stage-1, machine-local)
- **Ownership.** The **caller owns intent** (`TestEnvironment`, TestProjects). The **session owns derived
  state** (cache, artifacts) — never persisted, dropped on session close. Product owns nothing of the
  Orchestrator.
- **Lifecycle.** `open_session(toolchain profile) → BuildSession` → build/run N times → `close_session`
  (drops derived artifacts). Session lifetime = cache lifetime.
- **Error model.** No exceptions across the boundary (flat C ABI convention): build failures surface as
  `BuildFailure` in `RunReport.build_status`; per-test failures as `TestOutcome.status` (`ExecStatus`).
  Programmer/environment errors map to `core::Status` → the frozen `cdi_status` at the ABI.
- **Async / sync.** Builds and runs are long (compile + N processes) → **async by default**: run on a
  background worker, return a handle, deliver results incrementally. A synchronous convenience wrapper for
  scripting/CI.
- **Cancellation.** Reuse `cdi::execution::CancellationToken` — the dispatch loop checks it between tests;
  a cancelled run returns partial outcomes honestly (no fake completion).
- **Progress reporting.** A callback/event per completed `TestOutcome` and per build phase (assemble →
  render → compile → run), so the UI streams progress. Deterministic ordering (env → UUT → cases).
- **ABI shape (M18A extension).** Opaque `session` handle; `cdi_build_run(session, env_json, selection,
  progress_cb, cancel_flag) → cdi_status`; results streamed via the callback or pulled from the handle.
  Engine model types never cross the ABI — only the flat contract + JSON/DTOs.

---

## 5. Retrospective decisions (Accept / Reject / Defer) — for ADR-029

| Decision | Verdict | Justification |
|---|---|---|
| **BuildOrchestrator as its own static library** | **ACCEPT (in M1)** | The Product API/ABI needs a stable *compiled* seam to link; header-only into the managed/ABI layer bloats compile time and has no clean boundary. Extract when M1 binds an external consumer — not before (no consumer until then). |
| **Per-UUT vs environment-level signature model** | **ACCEPT (formalize in ADR-029)** | Implementation proved it: the env `BuildSignature` is a *summary*; the **per-UUT** key (`hash_combine(env code_hash, source_unit)`) is the *build unit*. M2 (history), M4 (project), and any future signature work reference build identity, so make it explicit now. |
| **Rich SmartStubs seam** | **ACCEPT the seam; DEFER the implementation (M5/ADR-030)** | The Orchestrator seam (S2.1 `StubOverrideNotice`) is correct and stays. The *engine* implementation is a gated, engine-change milestone with its own ADR — not part of the composition waves. |
| **Cache persistence strategy** | **DEFER** | No measured need; internal; not user-visible. Revisit only when session build-time is a measured bottleneck. Keep the current lookup+insert cache. |
| **History persistence strategy** | **ACCEPT as M2; decide store shape in design** | User-visible and model-ready. ADR-029 records the *milestone*; the store shape (derived run-store keyed by `run_id` vs folding into the persisted TestProject) is decided in M2 design — with the invariant that **history is derived, never Product intent**. |

---

## 6. Risk assessment

| Risk | Wave | Severity | Mitigation |
|---|---|---|---|
| **R1 — Re-opening the Engine freeze** (M5, M6) | B | **High** | Each engine-change milestone gets its own ADR (030/031), full **engine** regression, and byte-identity re-validation of the 186-harness corpus. Gate behind a measured need. Keep Wave A independent so value ships without it. |
| **R2 — ABI async/threading** (M1) | A | Medium | Reuse the frozen `CancellationToken`; background worker owns the session; no engine types cross the ABI; results streamed via callback. |
| **R3 — History leaking into Product intent** (M2) | A | Medium | History is a **derived** run-store; the `TestEnvironment` never gains run data. Enforce with the existing "Product → Core only" + a "no run data in Product" check. |
| **R4 — CBT over/under-selection** (M3) | A | Medium | Build on the *measured* RDL facts; validate CBT subset == full-run outcomes on the corpus; default to conservative (superset) selection when impact is uncertain. |
| **R5 — Static-lib extraction churn** (M1) | A | Low-Medium | Extract behind the existing header seams; the public headers already define the boundary; regression gate proves parity. |
| **R6 — Cross-environment isolation** (M4) | A | Low | Per-environment/per-signature work dirs already isolate builds; Project aggregation is read-only over independent RunReports. |

---

## 7. Architecture review — does Stage 3 preserve the ADR-028 guarantees?

Checked each guarantee against every milestone. **Reject any proposal that weakens one.**

| Guarantee | Wave A (M1–M4) | Wave B (M5–M6) |
|---|---|---|
| **ADR-028 (Orchestrator freeze)** | ✓ composition above the facade; no Orchestrator contract change | ✓ engine-side; Orchestrator seams unchanged |
| **One-way dependencies (Product → Core)** | ✓ the API layer is OUTSIDE Product (like the Orchestrator); Product still → Core | ✓ no Product change |
| **Build once / execute many** | ✓ reuse cache + dispatch; M3 selects, doesn't rebuild | ✓ M6 *strengthens* it (no rebuild on data) |
| **Identity execution** | ✓ Selection/DispatchMap; CBT produces Selections by identity | ✓ unchanged addressing |
| **Two-axis separation** | ✓ unchanged | ✓ M6 is the *payoff* of the two-axis design |
| **Immutable artifacts** | ✓ history/CBT read `shared_ptr<const>`, never mutate | ✓ unchanged |
| **Compiler isolation** | ✓ `IHarnessCompiler` unchanged | ✓ M6 adds a mode *behind* the seam |

**Rejections (hard invariants — any proposal doing these is rejected):** making Product reference Engine;
putting test **data** in the build cache key; exposing raw indices above dispatch; mutating cached
artifacts; adding a parallel status enum. **None** of the proposed milestones require any of these.

**One explicit caveat:** M5/M6 do not violate ADR-028 (which freezes the *Orchestrator*), but they modify
the **frozen Engine** (compiler-driven-frontend v1). That is a separate freeze; each must re-open it
deliberately via ADR-030/031 with the engine's own regression + byte-identity gates. This is why they are
Wave B, gated, and never allowed to block Wave A.

---

## 8. Final recommendation

**Adopt a two-wave Stage 3, and make ADR-029 codify the split.**

- **Wave A — "Usable & Fast" (compose on the frozen Engine, no engine risk):**
  **M1 Public Build/Run API** (+ BuildOrchestrator static lib) → **M2 Test Run History** →
  **M3 Change-Based Testing** → **M4 Multi-Environment/Project.**
- **Wave B — "Engine Capability Expansion" (gated, own ADRs, engine regression + byte-identity):**
  **M5 Rich SmartStubs (ADR-030)** and **M6 Data-driven Harness (ADR-031)** — parallel to Wave A, never
  blocking it.
- **Not a milestone:** cache eviction/persistence — opportunistic on measured need.

**Minimum Viable Stage 3 = M1 + M2.** M1 makes the entire completed engine usable from the product; M2
gives run history. Together they convert Stage 2's internal machinery into a shipping product capability —
with zero engine risk.

**Roadmap, checkpoints, gates:**
- **Regression gate (full suite, currently 4159 → 0 failures) after every milestone.** Wave B additionally
  runs the **engine** regression + **byte-identity** re-validation.
- **Review checkpoints:** after **MVP (M1+M2)**; after **Wave A (M4)**; and a mandatory **engine-freeze
  re-open review** before *each* Wave-B milestone.
- **ADR-029** records: the two-wave split, the milestone set, the five retrospective decisions (§5), the
  per-UUT signature model formalization, and the rule that engine-change milestones require their own ADRs.

**Bottom line:** the implemented Stage 2 changed the priorities. The right Stage 3 is **not** "start the
biggest deferred feature" (Data-driven Harness) — it is **expose what's built (M1), make it informative
(M2) and fast (M3), scale it (M4)** on the frozen Engine first, and treat the two engine-change items as a
separate, gated wave. This maximizes user value per unit of architectural risk and keeps every ADR-028
guarantee intact.

**Stop after design. This document is the foundation for ADR-029; no Stage 3 implementation begins until it
is accepted.**
