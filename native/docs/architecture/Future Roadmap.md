# CanDoIt — Future Roadmap

**Task 6.** The implementation roadmap implied by *Canonical Architecture.md*, expressed as **product
capabilities**, not implementation tasks. Ordered by **architectural value** (does it establish or
protect a boundary?), not feature count. Reference: *Canonical Architecture.md*, *Product Object
Model.md*, *Engine Responsibilities.md*.

**This is a roadmap, not an implementation plan.** Each milestone states Goal / Reason / Dependencies /
Expected outcome at the capability level. Scoping, gating, and measurement remain per-milestone decisions
made when that milestone is actually taken.

**Framing.** The engine is frozen and complete. Every milestone below is **product-layer assembly or
surfacing** — turning existing engine capability into a persisted, editable, user-facing Environment.
Nothing here redesigns the engine.

---

## P0 — The Environment as a First-Class, Persisted Object

- **Goal.** Establish `TestEnvironment` as the atomic, declarative, persisted definition — the source of
  truth — with its search list and unit selection, and a clean persistence boundary (definition persisted;
  harness/results regenerated).
- **Reason.** This is the keystone of the whole architecture. Every other product capability hangs off a
  persisted Environment. Until it exists, decisions have nowhere durable to live and the "nothing
  generated becomes truth" rule cannot be enforced.
- **Dependencies.** None new — reuses Analysis and Generation as-is; reuses the M10 test model for the
  test axis.
- **Expected outcome.** A user can create, save, close, and reopen an environment; its definition
  round-trips deterministically; the harness is regenerated from it and is never a source of truth.

## P1 — Editable Isolation: Unit Roles + Stub Decisions (with the Dependency View)

- **Goal.** Add the three unit roles (UUT / StubbedDependent / DontStub) and per-function SBF as
  **persisted, user-editable** StubConfiguration, seeded by the linkage policy's isolation-first proposal,
  and surface it through a **Dependency View** that edits it.
- **Reason.** Isolation control is the defining interaction of a VectorCAST-class tool and the single most
  visible current gap. It also cements the ownership split: policy *proposes*, Environment *stores*,
  Generation *consumes*.
- **Dependencies.** P0 (somewhere to persist decisions); reuses RDL1 closure + RDL2 policy (as proposer)
  + the `deps` fact export.
- **Expected outcome.** A user sees units and functions in a tree, accepts or overrides the default
  isolation, and rebuilds; decisions persist and drive the harness. Per-edge "reason for dependency" is
  available (a capability VectorCAST lacks).

## P2 — Per-Environment Build & Coverage Configuration

- **Goal.** Bind a **CompilerConfiguration** into each environment (replacing reliance on a global
  env-var/profile seam) and make **coverage kind** a persisted per-environment setting honoured by
  rebuild.
- **Reason.** Compatibility and correctness require the toolchain and coverage choice to travel *with* the
  environment under SCM, not as process-global state. This also removes a hidden coupling (build behaviour
  depending on the ambient environment rather than the definition).
- **Dependencies.** P0; reuses the M17 backends and M13 coverage engine unchanged.
- **Expected outcome.** An environment fully specifies how it is built and measured; moving it to another
  machine or CI reproduces the same build and coverage without external configuration.

## P3 — Execution, Results & Evidence Surfaced Through the Environment

- **Goal.** Present execution results, oracle verdicts, coverage, and reports as **runtime views over the
  Environment**, with a clear built/dirty status signal and reopen-reuses-results semantics.
- **Reason.** Closes the user loop (configure → build → run → review) entirely within the product object,
  and enforces that results are runtime evidence, never persisted intent.
- **Dependencies.** P0–P2; reuses M11 oracle, M13 coverage, M16 reporting as pure consumers.
- **Expected outcome.** A user runs an environment and reviews pass/fail, regression status, coverage, and
  traceability in place; results are regenerable and never confused with the definition.

## P4 — User Code & Custom Stubs

- **Goal.** Add persisted **UserCode** (hand-written stub bodies / setup) that Generation compiles into
  the harness, referenced by StubConfiguration as a stub mechanism.
- **Reason.** Real environments need bespoke stub behaviour the generator can't infer; without it, complex
  units can't be isolated realistically. It's a bounded addition once the Environment and stub layers
  exist.
- **Dependencies.** P0–P1.
- **Expected outcome.** A user replaces a generated stub with authored behaviour that survives rebuilds
  and is versioned with the definition.

## P5 — Multi-Environment Project & Orchestration

- **Goal.** Promote **TestProject** to organise many environments under compiler/testsuite groupings with
  aggregate build/execute status (the full VectorCAST/Manage analogue).
- **Reason.** Needed for team/CI-scale use across many units and configurations; deferred until
  single-environment parity is solid so the Project doesn't ossify around an immature Environment.
- **Dependencies.** P0–P3 (a stable Environment to group).
- **Expected outcome.** A user manages a suite of environments across compilers/configurations from one
  project, with roll-up status and batch build/execute.

## P6 — Programmatic Model Access (DataAPI-equivalent)

- **Goal.** Offer a stable, model-level query/scripting surface over the Environment (units, functions,
  params, globals, test cases, results) — the VectorCAST DataAPI analogue — layered on the existing ABI.
- **Reason.** Enables CI integration, custom reporting, and third-party tooling without coupling callers
  to engine internals; protects the UI-decoupling boundary by giving external consumers a sanctioned path.
- **Dependencies.** P0–P3.
- **Expected outcome.** Scripts and integrations read and drive environments through a documented model
  API rather than reaching into internals.

## P7 — Optional Intelligence Overlays

- **Goal.** Add the opt-in enhancements from *../vectorcast-research/Recommended Architecture.md* Part B:
  isolation-/execution-impact estimation, dependency recommendations, one-click recommended environment,
  environment validation, dependency health checks.
- **Reason.** These are CanDoIt's differentiation over VectorCAST — and they are cheap because the engine
  already computes what they need (RDL1 closure stats, RDL2 `measure_stub_impact`, ADR-026 counterfactual
  method). They must remain overlays so the familiar workflow is untouched.
- **Dependencies.** P1–P3 (something to advise about).
- **Expected outcome.** A user can opt into guidance and impact estimates; a user who ignores them sees
  the exact VectorCAST-familiar workflow.

---

## Sequencing rationale

```
P0 Environment object ─┬─► P1 Isolation + Dependency View ─┬─► P3 Results/Evidence ─┬─► P5 Project
                       ├─► P2 Compiler/Coverage config ────┘                        ├─► P6 DataAPI
                       └────────────────────────────────► P4 User code             └─► P7 Overlays
```

- **P0 first, always.** It is the boundary keystone; everything else depends on a persisted Environment.
- **P1 before P2–P4** because isolation is the defining interaction and it validates the policy/store/
  consume split under real use.
- **P5–P7 last** because they are scale and differentiation, valuable only on top of a solid single
  Environment.

## Prioritisation principle (restated)

Order is by **architectural value**: a milestone ranks higher if it *establishes or protects a boundary*
(P0 persistence boundary, P1 ownership split, P2 build-config locality) than if it *adds a feature*
(P5 orchestration, P7 overlays). Feature count is explicitly not the ordering criterion.
