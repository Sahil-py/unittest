# ADR-028 — Build Orchestrator Stage 2 Design Freeze

**Status:** Accepted.
**Scope:** Build Orchestrator Stage 2 (`cdi::build`).
**Supersedes wording in:** the previous conformance review's "D2 = Product references Engine TestProject"
phrasing (withdrawn; see §2).

**Context.** Stage 1 delivered the Orchestrator skeleton (toolchain-profile registry, machine-local
`resolve_profile`, `CompilerConfiguration → BackendConfig`, CDI-CONFIG-0013 hardening). A sequence of
reviews then settled the Stage 2 design end-to-end: execution model, unit-testing domain model, VectorCAST
conformance, environment ownership (D2), user-workflow/feature evaluation, the Stage 2 implementation plan,
the readiness review (CONDITIONAL GO), the blocking-spec resolution (GO), and the implementation backlog.
This ADR freezes the outcome so implementation proceeds against a fixed contract. It records decisions; it
does not re-argue them (rationale lives in `docs/P3-Execution/`).

---

## 1. What is frozen

| Area | Frozen decision | Source |
|---|---|---|
| **Architecture** | `Product → Build Orchestrator → Engine`. Product references **Core only**; the Orchestrator composes Product + Engine; the Engine is an unchanged backend. | Execution/Domain/Ownership reviews |
| **Ownership** | The Environment **logically owns** its tests; the **Build Orchestrator owns** the Environment↔TestProject **identity** association, the build pipeline, the cache, and identity dispatch. No Product→Engine references. | D2 (Ownership Review, §2) |
| **Public interfaces** | `RenderRequest`, `HeaderBundle`, `BuildSignature`/`DataFingerprint`, `BuildArtifact`(+`DispatchMap`), `TestOutcome`, `RunReport`, `Selection`, `IHarnessCompiler`, `BuildTrace`. Value-type DTOs in `cdi::build`. | S2.0 contracts (Backlog) |
| **Build pipeline** | S2.1 Association & RenderRequest → S2.2 Two-axis Signature → S2.3 Harness Build (render + compile) → S2.6 Facade. | Stage 2 Plan |
| **Cache** | One executable **per environment**, keyed on the **code-axis** `BuildSignature`; derived, **never persisted**; test-data axis tracked separately. | S2.2/S2.4 |
| **Identity execution** | Address test cases by stable identity `(source_unit, cut, name)`; dispatch to the harness index via `DispatchMap`; build-once/run-many via `exe <index>` + `proc.h::run_process_timeout`. | S2.5 |
| **HeaderBundle** | `{compat, runtime}` from the engine **frontend** `CompilerProfile` (+coverage flag), model-independent, generated **once per profile**. | Blocking-Spec Resolution §1 |
| **Compile strategy** | Orchestrator-owned build-once/run-many (the engine seam fuses+hides the exe); `IHarnessCompiler` for cl.exe (via vcvars) and gcc (host + cross); self-contained single-file harness — **no include/library paths** at compile. | Blocking-Spec Resolution §3 |
| **Filesystem layout** | Per-environment/per-signature working dir under the machine-local derived root; `harness.c`, exe, and compile/run logs colocated; summary parsed from `CDI_TESTS total=N passed=M`. | Blocking-Spec Resolution §3 |

The two naming'd concepts stay distinct and **must not be conflated**: the **toolchain profile**
(`cdi::build`, e.g. `"gcc-host"`/`"host-msvc"`) selects the compiler; the **frontend `CompilerProfile`**
(engine, e.g. `TASKINGProfile`) drives the HeaderBundle.

## 2. D2 — the corrected ownership decision (final)

The Environment is the **logical** owner of its tests; **physical** persistence stays split (Product stores
the definition, the Engine's `TestProject` stores test data), joined by **TU identity**; **runtime**
coordination is the Orchestrator's. There is **no** Product→Engine object reference. The earlier
"formalize `Product::Environment → Engine::TestProject`" wording is **withdrawn**; the mechanism is an
identity join owned by the Orchestrator. User-workflow evaluation confirmed this is invisible to the
engineer, so the decision carries no user cost. **Not to be revisited.**

## 3. Known deferred items (accepted, non-blocking)

Deferred by decision, not oversight. Stage 2 must **not** design around them, only **not preclude** them —
each attaches at an existing seam (verified in the Extension-Point review):

| Deferred item | Attaches at | Note |
|---|---|---|
| **Rich SmartStubs** (per-function stub overrides) | S2.1 stub mapping + a future Engine generation input | The one **known Engine gap**: `TestProjectBuilder::build`/`render_suite` accept no explicit per-function stub policy (stubs are analysis-derived). Stage 2 honors the default auto-stub model and **surfaces** unsupported overrides as diagnostics — never silently. |
| **Data-driven harness** | S2.2 code-axis cache key + `IHarnessCompiler` seam | Removes the rebuild-on-data-edit; Engine milestone. |
| **Change-Based Testing** | S2.5 injectable `Selection` + RDL facts | Run only affected identities. |
| **Groups / Suites** | Named `Selection`s / sets of environments | Many-to-many membership, modeled as selection, never ownership. |
| **Additional coverage** (function / function-call, …) | Coverage flag pass-through + `RunReport` coverage hook | Additive kinds. |

## 4. Change rule

**Future changes to anything in §1 must be justified by an implementation finding, a defect, or a new
requirement — never by a speculative improvement.** A proposed change cites the finding/defect/requirement,
and (if it touches ownership, interfaces, or the Engine boundary) supersedes the relevant row here via a
new ADR. The deferred items in §3 are **already accepted**; scheduling them is a roadmap decision, not a
re-opening of this freeze.

---

**Conclusion.** Stage 2's architecture, interfaces, ownership, pipeline, cache, identity execution,
HeaderBundle, compile strategy, and filesystem layout are frozen and implementation-ready (GO). The one
Engine gap (per-function stub override) is known, bounded, surfaced-not-hidden, and owned by the Rich
SmartStubs roadmap item. Implementation proceeds against the Stage 2 backlog under the change rule above.
