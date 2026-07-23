# CanDoIt Compatibility Report — Mapping VectorCAST onto CanDoIt

**Task 11.** Written *only after* Tasks 1–10. Compares the reverse-engineered VectorCAST architecture
with CanDoIt's current state (M4–M18A, Environment subsystem, RDL1/RDL2). No artificial mappings:
where the architectures differ in kind, the difference is reported, not smoothed over. Labels:
**FACT** (about VectorCAST, cited elsewhere), **INFERENCE**, **HYPOTHESIS**; CanDoIt-state claims are
marked **[CDI-known]** (from milestone records) or **[CDI-infer]**.

---

## 1. The one structural difference that explains all the others

**INFERENCE.** VectorCAST is organised **top-down around the Environment**: the Environment is the
first-class, persisted object, and analysis/generation/execution are services beneath it. CanDoIt was
built **bottom-up from the compiler frontend**: a strong analysis+generation+execution engine exists
first, and the "environment" (EM1/EM2) is a comparatively recent, in-memory, largely engine-internal
concept. **[CDI-known]** — the milestone order (M4 frontend → … → M17 execution → M18A UI, with EM/RDL
late) confirms this.

Consequence: the CanDoIt gaps are **not** scattered engine deficiencies — they cluster at the
*top of the stack* (the durable, user-facing Environment object and its editing surface). CanDoIt has
the pieces VectorCAST assembles *below* the Environment; it has not yet assembled the Environment
*itself* as VectorCAST defines it.

## 2. Already implemented (parity or better)

| Area | VectorCAST | CanDoIt | Note |
|---|---|---|---|
| **Dependency analysis** | Search-List symbol resolution; TU + function granularity (FACT) | M6 call graph + external classification; RDL1 `DependencyClosureBuilder` (transitive, deterministic, fact-derived) **[CDI-known]** | CanDoIt's closure is explicit and measured (RDL1: ~70% corpus, deterministic). VectorCAST does not appear to expose a transitive closure as a first-class artefact — **CanDoIt is ahead here.** |
| **Stub generation** | prototype + generated + user (FACT) | M7 stubs: counters, arg capture, configurable returns, deterministic globals — verified executing **[CDI-known]** | Parity on generated/prototype; **user-code stub is the gap** (see §4). |
| **Harness generation** | deterministic build (FACT) | M7; RDL2 proved 372/372 byte-identical, execution-identical **[CDI-known]** | Parity; CanDoIt has a measured determinism proof. |
| **Execution** | build + host/target (FACT) | M17 pluggable backends (Host-MSVC/GCC/TASKING) via BackendManager **[CDI-known]** | Parity; CanDoIt's backend abstraction is explicit. |
| **Test cases** | `.tst`, function-keyed (FACT) | M10 canonical *versioned* TestCase + JSON + migration **[CDI-known]** | **CanDoIt is ahead**: explicit schema versioning + migration. |
| **Oracles / verification** | expected values, pass/fail (FACT) | M11 golden/user/spec + regression + history; Regression≠Correctness **[CDI-known]** | **CanDoIt is ahead.** |
| **Coverage engine** | Stmt/Branch/MC-DC/… (FACT) | M13 statement/branch/decision/condition, ctc-surviving probes **[CDI-known]** | Engine parity (MC/DC pairing depth to confirm — **[CDI-infer]**). |
| **Reporting / certification** | traceability, coverage, DO-178 evidence (FACT) | M16 traceability matrix + cert report + schema v2 **[CDI-known]** | Parity. |
| **Auto test generation** | ATG / basis path (FACT) | M8 Strategy + M9 TestGen + M14 Expansion + M15 Selection **[CDI-known]** | **CanDoIt is ahead** (strategy/expansion/minimization pipeline). |

## 3. Partially implemented

| Area | What exists in CanDoIt | What's missing for VectorCAST parity |
|---|---|---|
| **Environment as an object** | `EnvironmentModel`, `ObjectInstance`, `Fixture`, serialization (`CDIENV`) **[CDI-known]** | It models *fixtures/objects for construction*, not the VectorCAST *environment definition* (unit roles + stub decisions + compiler config + search list) as one saved, reopenable unit. Different purpose. |
| **Stub configuration** | `LinkagePolicy` (Current vs DependencyClosure), analysis-only, not persisted **[CDI-known]** | Persistent, **user-editable per-unit and per-function** stub state (SBF, don't-stub) that survives reopen and drives the build. |
| **Compiler configuration** | CompilerProfiles + `CDI_HOST_GCC` seam **[CDI-known]** | A per-environment saved compiler config (the `CCAST_.CFG` analogue) *bound into the environment definition*, not an env var / global profile. |
| **Coverage configuration** | strong engine (M13) | Coverage *kind* as a persisted per-environment setting that a rebuild honours. |
| **DataAPI** | flat C ABI (`cdi_project_get_function`, callees, …) + managed console **[CDI-known]** | A model-level query API over Units/Functions/Params/Globals/TestCases with stable object identity (VectorCAST DataAPI-equivalent). |
| **Reopen/regenerate loop** | TestModel reload→render→run proven **[CDI-known]** | Reopen of the *whole environment definition* (roles + compiler + search list + stubs), not just the test-case model. |

## 4. Missing

| Area | VectorCAST (FACT) | CanDoIt |
|---|---|---|
| **Dependency View (GUI)** | tree with unit/function nodes, "Stubbed Subprograms" grouping, checkbox stub toggling, expand/collapse | No dependency tree in M18A; only the `deps` fact export + closure builder exist **[CDI-known]**. This is the single most visible missing surface. |
| **Manage Project (multi-environment)** | `.vcm` XML: compilers × testsuites × environments + status | `cdi_project` is single-environment; no multi-env/testsuite/compiler-matrix tree **[CDI-infer]**. |
| **User/custom stub code** | hand-written stub bodies persisted in the environment | Not a first-class persisted user-code block **[CDI-infer]**. |
| **`don't-stub` role** | `ENVIRO.DONT_STUB`: not-UUT, not-stubbed, still instrumentable | No explicit third role between real-UUT and stubbed **[CDI-infer]**; RDL2's `Linkage` is binary (Real/Stubbed). |
| **Declarative environment script** | `.env` as the SCM source-of-truth that regenerates everything | CanDoIt persists TestModel + EnvironmentModel separately; no single declarative environment definition **[CDI-infer]**. |

## 5. Architectural mismatches (report, don't force)

1. **Binary linkage vs three-role model.** RDL2 models linkage as **Real | Stubbed** (per TU).
   VectorCAST has **three** unit roles (UUT / stubbed-dependent / don't-stub) *and* function-level SBF.
   Forcing RDL2's binary policy onto VectorCAST's model would lose the don't-stub and per-function
   states. **Report:** CanDoIt needs a richer role enum and function-level granularity, not a mapping.

2. **Policy-as-analysis vs decision-as-persistent-state.** RDL2 `LinkagePolicy` is an *analysis-time
   computation* (deliberately, per ADR-027 — analysis-only, no build effect). VectorCAST's stub state
   is *persisted user intent* that the build obeys. These are complementary, not the same thing: a
   policy could *propose* the default stub state, but VectorCAST-compatibility requires the state
   itself to be editable and saved. **Report:** keep the policy as a recommender; add a persisted,
   editable stub-decision layer above it.

3. **Environment = fixtures vs Environment = definition.** CanDoIt's `EnvironmentModel` is about
   *constructing objects for a test* (fixtures, ConstructorResolver). VectorCAST's Environment is the
   *whole test configuration*. Same word, different scope. **Report:** do not overload
   `EnvironmentModel`; the VectorCAST-Environment is a new, larger container that *may hold* fixture
   info as one part.

4. **Config via env-var/global profile vs per-environment config file.** `CDI_HOST_GCC` and global
   CompilerProfiles are process/global; VectorCAST binds compiler config *into each environment*.
   **Report:** compatibility needs per-environment compiler configuration, not a global seam.

5. **Closure-first vs isolation-first defaults.** RDL1/RDL2 measured a ~70% closure and CanDoIt is
   weighing closure linkage; VectorCAST's default is **isolation-first** (UUT real, dependents
   stubbed). **Report:** for compatibility the *default* must be isolation-first; closure linkage is an
   opt-in, matching ADR-027's own recommendation to keep the current (isolating) default.

## 6. Potential simplifications (INFERENCE)

- CanDoIt already has the hard parts VectorCAST is famous for (deterministic generation, pluggable
  execution, coverage, oracles, auto-gen). The remaining work is **assembly and surfacing**, not new
  engine capability.
- RDL1's `DependencyClosureBuilder` and the `deps` fact export can **feed the Dependency View
  directly** — the "reason for dependency" that VectorCAST lacks is already computable from CanDoIt's
  edges (`<from> -> <symbol> -> <to>`). CanDoIt can match VectorCAST's view *and* exceed it on
  explainability with no new analysis.
- M10's versioned TestCase + migration means CanDoIt does **not** need to copy `.tst`'s format; it
  needs an import/export bridge if `.tst` interop is a goal, nothing more.

## 7. Bottom line

**INFERENCE.** CanDoIt is *engine-complete relative to VectorCAST* and *environment-incomplete*. The
compatibility gap is a coherent, bounded piece of work: promote "Environment" to a first-class,
persisted, user-editable object (roles + stub decisions + per-env compiler + coverage + search list),
give it a Dependency View to edit, and optionally a multi-environment Project above it. The engine
underneath already exists and, in several areas (closure explainability, versioned tests, oracle
model, auto-gen), is ahead. Recommended shape in *Recommended Architecture.md*.
