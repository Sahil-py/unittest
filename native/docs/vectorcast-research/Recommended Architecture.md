# Recommended Architecture — CanDoIt for VectorCAST Compatibility

**Tasks 13 & 14.** Task 13 recommends a **maximum-compatibility** architecture *first* — no
improvements, no workflow redesign, mirror VectorCAST. Task 14 then lists **optional** enhancements
that must not disturb the familiar workflow. This is an architecture recommendation, **not** an
implementation plan and **not** a mandate to build — per the task rules, nothing here is to be
implemented now. Labels: **RECOMMENDATION**, with **INFERENCE**/**FACT** where a claim needs grounding.

---

## Part A — VectorCAST-Compatible Architecture (Task 13)

**Design rule for this part:** where VectorCAST made a choice, mirror it. Defer every "CanDoIt could do
better" idea to Part B.

### A.1 Promote **Environment** to a first-class, persisted object

**RECOMMENDATION.** Introduce a top-level `TestEnvironment` that is the atomic testable unit and the
SCM source-of-truth, mirroring VectorCAST's `.env` + `CCAST_.CFG` split:

```
TestEnvironment            (persisted, declarative — the "definition")
  name, path
  compilerConfig  ─────────► per-environment toolchain/flags/target  (CCAST_.CFG analogue)
  searchList      ─────────► source dirs + include paths + defines    (ENVIRO.SEARCH_LIST)
  units[]         ─────────► { file, role: UUT | StubbedDependent | DontStub }
  stubDecisions[] ─────────► per-unit stub + per-function SBF + UUT-internal stub
  coverage        ─────────► kind + exclusions
  execution       ─────────► host/target, timeout
  userCode[]      ─────────► custom stub / setup blocks
  testCases[]     ─────────► reuse M10 versioned TestCase (already exists)
```

**INFERENCE — reuse, don't rebuild.** The engine services beneath already exist: analysis (M6, RDL1),
generation (M7), execution (M17), coverage (M13), oracles (M11), tests (M10), reporting (M16). The
`TestEnvironment` is a **container + declarative persistence layer** over them, not new engine work.

**RECOMMENDATION — keep VectorCAST's persistence boundary exactly:** persist the definition + test
cases + user code; regenerate harness/executable/parse-db/coverage/results. This gives byte-level
reproducibility (RDL2 already proved CanDoIt's generator is deterministic) and SCM-friendliness.

### A.2 Adopt VectorCAST's **three unit roles + function-level SBF**

**RECOMMENDATION.** Replace RDL2's binary `Linkage {Real, Stubbed}` (at the *decision* layer, not the
policy layer) with the VectorCAST role model:

```
UnitRole    ∈ { UUT, StubbedDependent, DontStub }
FunctionStub ∈ { Real, Stubbed(prototype | generated | user) }   // enables SBF + UUT-internal stubs
```

- **FACT (VectorCAST):** SBF and `ENVIRO.DONT_STUB` are distinct, documented states. Compatibility
  requires representing all three roles and per-function stubbing.
- **RECOMMENDATION:** keep RDL2 `LinkagePolicy` **as the default-proposer** — `CurrentPolicy` seeds
  the isolation-first default (UUT real, dependents stubbed), exactly VectorCAST's out-of-the-box
  posture. The *policy computes a proposal; the persisted stubDecisions are the editable truth.*

### A.3 Per-environment **Compiler Configuration** (CCAST_.CFG analogue)

**RECOMMENDATION.** Bind compiler config into the environment (not the `CDI_HOST_GCC` global seam):
a `CompilerConfig` record (toolchain path, flags, target word sizes, dialect switches) persisted with
the environment and selected from a CompilerProfile template — mirroring "compilers created from a
template." Rebuild honours the current config (VectorCAST FACT: changed build settings apply on
rebuild).

### A.4 **Dependency View** driven by existing facts

**RECOMMENDATION.** Build the GUI tree VectorCAST users expect, fed by the `deps` export + RDL1:

- node types: UUT, StubbedDependent, DontStub, Function, PrototypeStub, Global;
- a **"Stubbed Subprograms"** group for prototype stubs (match VectorCAST's grouping — FACT);
- **checkbox** toggling of stub state per unit/function → edits `stubDecisions` → marks the
  environment dirty (needs rebuild);
- expand/collapse unit→function; filter/search.

**INFERENCE.** CanDoIt already computes everything this view needs; it is a presentation + edit-binding
layer, not new analysis.

### A.5 **Build / Execute** status and reopen

**RECOMMENDATION.** Mirror VectorCAST's derived status signal (a `UNITDATA.VCD`-equivalent
built-marker), a dirty flag when a build-affecting setting changes, and a reopen path that loads the
definition and reuses on-disk results until rebuild. M10's proven reload→render→run is the seed.

### A.6 (Optional-for-compat) **Project** layer

**RECOMMENDATION — P2.** A `TestProject` grouping many `TestEnvironment`s under compiler/testsuite
nodes (the `.vcm` analogue) is needed for *full* Manage-compatibility but not for single-environment
parity. Recommend deferring until single-environment compatibility is solid.

### A.7 Compatibility architecture — one picture

```
TestProject (P2)                         ← .vcm analogue (multi-env, compilers, testsuites)
  └── TestEnvironment (P0)               ← .env + CCAST_.CFG analogue (declarative, persisted)
        ├── CompilerConfig (P1)          ← per-env toolchain
        ├── SearchList (P0)
        ├── Units + roles (P0/P1)        ← UUT / StubbedDependent / DontStub
        ├── StubDecisions (P1)           ← unit + SBF; seeded by LinkagePolicy (reuse RDL2)
        ├── Coverage kind (P2)
        ├── UserCode (P2)
        └── TestCases (done)             ← reuse M10
                 │
   ┌─────────────┴───────────── engine (already exists) ─────────────┐
   M6/RDL1 analysis   M7 generation   M17 execution   M13 coverage
   M11 oracles        M16 reporting   M8/M9/M14/M15 auto-gen
                 │
        Dependency View (P1)            ← GUI over deps facts + closure
        DataAPI (P2)                    ← model query layer over the environment
```

**Priority summary (compat only):** P0 = Environment object + declarative persistence + search list +
unit roles. P1 = editable stub decisions (incl. SBF), per-env compiler config, Dependency View,
reopen/dirty/rebuild. P2 = Project layer, coverage-as-setting, user code, DataAPI.

---

## Part B — Optional Enhancements (Task 14)

**Constraint (restated):** every item below is **optional** and **off the primary path**. A VectorCAST
user must be able to ignore all of them and still follow the exact familiar workflow. These are
*additions*, never *replacements*.

| Enhancement | What it adds | Why CanDoIt can do it cheaply | Guardrail |
|---|---|---|---|
| **Reason-for-dependency** | Per node, *which call edge* pulled a unit in (`from -> symbol -> to`) | RDL1 already records `edges`; VectorCAST's view lacks this (HYPOTHESIS) | A tooltip/detail pane; the tree looks identical without it |
| **One-click recommended environment** | Auto-seed roles + stubs from `LinkagePolicy` (isolation-first) | RDL2 policies already compute this | A button; user can still configure everything by hand |
| **Isolation-impact estimation** | "Making unit X real links N more TUs, stubs M fewer functions" | RDL2 `measure_stub_impact` already computes exactly this (MEASURED) | Shown on hover before a change; no effect unless invoked |
| **Execution-impact estimation** | Predict newly-executable CUTs from a stub change | ADR-026 counterfactual method exists | Advisory only |
| **Automatic dependency recommendations** | Suggest which dependents to make real to fix partially-initialised objects | ADR-026 root-cause + closure | Suggestions, never auto-applied |
| **Environment validation** | Warn on unreachable UUTs, unresolved externals, stale build | M6 reachability + external classification | Non-blocking diagnostics |
| **Dependency health checks** | Flag cycles, over-broad closures (e.g. the ~70% case), god-units | RDL1 closure stats (MEASURED: avg 5.62/8) | Report card; informational |
| **Closure linkage mode** | Opt-in "link the closure real" for constructibility | RDL1/RDL2 built + measured | Off by default; ADR-027 already recommends isolation-first default |

**RECOMMENDATION.** Ship Part A with an **isolation-first default identical to VectorCAST**, then
expose Part B strictly as opt-in overlays. This keeps CanDoIt drop-in-familiar for VectorCAST
engineers while letting CanDoIt's real advantages (fact-derived explainability, measured impact,
versioned tests, richer oracles, auto-gen) show up only when a user reaches for them.

---

## What this document is not

Per the task rules: this is reverse-engineering + architecture recommendation only. **No code, no
classes, no implementation plan, no commits.** The engine components referenced (M6/M7/M10/M11/M13/
M16/M17, RDL1/RDL2) are cited as *existing* capability to reuse, not as things to modify. Any decision
to build the `TestEnvironment` object, the role model, or the Dependency View is a separate, gated
milestone to be scoped on its own.
