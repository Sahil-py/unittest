# CanDoIt — Product Object Model

**Task 2.** The primary product objects, conceptually. **No implementation classes** — each entry is a
product concept with purpose, ownership, persistence, relationships, and lifecycle. Reference:
*Canonical Architecture.md*.

Persistence values use the four categories from *Canonical Architecture.md* §5:
**Persistent** (source of truth, SCM) · **Derived** (recomputable cache) · **Generated** (rebuildable) ·
**Runtime** (transient evidence).

---

## 1. Object catalogue

### TestProject
- **Purpose.** Optional top-level container grouping many environments under compiler/testsuite
  organisation; the unit of SCM for a whole testing effort. (VectorCAST `.vcm` analogue.)
- **Ownership.** Owns the set of TestEnvironments and the compiler/testsuite organisation; owns nothing
  about *how* any single environment is built.
- **Persistence.** **Persistent.**
- **Relationships.** `TestProject 1──< N TestEnvironment`; organises them under Compiler and TestSuite
  groupings.
- **Lifecycle.** Created optionally at the start; long-lived; environments join/leave over time. An
  environment can exist without a project.

### TestEnvironment
- **Purpose.** The atomic testable unit — the declarative definition of one harness (what/how-isolated/
  how-built/how-measured). The centre of the product.
- **Ownership.** Owns all user intent for one harness: its compiler config, search list, unit roles,
  stub decisions, coverage/execution config, user code, and test suites. Owns **no** derived or generated
  artifact.
- **Persistence.** **Persistent** (the definition). Its harness/results are Generated/Runtime and live
  beside it but are not part of the definition.
- **Relationships.** Owned by `TestProject` (optionally); owns `CompilerConfiguration`, `SearchList`,
  `Unit[]`, `StubConfiguration`, `CoverageConfiguration`, `ExecutionConfiguration`, `UserCode[]`,
  `TestSuite[]`. References the engine's `DependencyGraph` (derived) but does not own it.
- **Lifecycle.** Create → configure → analyze → edit decisions → generate → build → execute → review →
  save; reopen → modify → regenerate → re-execute. The definition survives every rebuild.

### CompilerConfiguration
- **Purpose.** How to build this environment: toolchain, flags, target word sizes, dialect switches.
  (VectorCAST `CCAST_.CFG` analogue.) Per-environment, seeded from a reusable compiler template/profile.
- **Ownership.** Owned by the TestEnvironment (bound into it), not a global process setting.
- **Persistence.** **Persistent.**
- **Relationships.** `TestEnvironment 1──1 CompilerConfiguration`; instantiated from a compiler template
  that may live at the TestProject level.
- **Lifecycle.** Set at creation; editable; a change requires rebuild to take effect.

### SearchList
- **Purpose.** Where code is found: source directories, include paths, defines. Determines which symbols
  resolve to real definitions vs prototype-only (drives real/stub classification).
- **Ownership.** Owned by the TestEnvironment.
- **Persistence.** **Persistent.**
- **Relationships.** Input to Analysis; changing it changes the `DependencyGraph` and the real/stub split.
- **Lifecycle.** Set early; editable; a change triggers re-analysis and rebuild.

### DependencyGraph
- **Purpose.** The engine's map of caller→callee edges with each callee annotated by definition-locus
  (in-SearchList unit vs prototype-only) and granularity (unit + function). The factual basis for stub
  decisions and the Dependency View.
- **Ownership.** Owned by the **engine (Analysis)**. The product layer *reads* it; it never edits it.
- **Persistence.** **Derived** — recomputed from source + SearchList; a cache, never a source of truth.
- **Relationships.** Produced by Analysis from `SearchList` + `Unit[]`; consumed by StubConfiguration
  defaults, the Dependency View, and Generation.
- **Lifecycle.** Recomputed whenever units or search list change; disposable.

### Unit (with UnitRole)
- **Purpose.** A compilation unit in the environment and its role: **UUT** (real + instrumented),
  **StubbedDependent** (functions replaced by stubs), or **DontStub** (neither UUT nor stubbed, still
  instrumentable). (VectorCAST three-role model.)
- **Ownership.** The *set of units and their roles* is user intent owned by the TestEnvironment; the
  unit's *parsed contents* are derived (owned by Analysis).
- **Persistence.** Role/selection **Persistent**; parsed contents **Derived**.
- **Relationships.** `TestEnvironment 1──< N Unit`; a Unit contains Functions (derived); a Unit's role
  interacts with StubConfiguration.
- **Lifecycle.** Selected/roled by the user; re-parsed on change; role survives rebuild.

### StubConfiguration
- **Purpose.** The persisted, user-editable isolation boundary: per-unit stub, per-function SBF,
  UUT-internal stub, don't-stub. The user's half of dependency configuration.
- **Ownership.** Owned by the TestEnvironment. A `LinkagePolicy` (engine) may *propose* defaults; the
  decisions themselves are owned here.
- **Persistence.** **Persistent** (decisions). Stub *bodies* are **Generated**.
- **Relationships.** Seeded from `DependencyGraph` + policy proposal; edited via the Dependency View;
  consumed by Generation.
- **Lifecycle.** Defaulted at analysis; edited freely; a change requires rebuild.

### CoverageConfiguration
- **Purpose.** What to measure: coverage kind (Statement / Branch / Decision / Condition / MC-DC / …) and
  exclusions.
- **Ownership.** Owned by the TestEnvironment.
- **Persistence.** **Persistent** (the setting). Coverage *data* is Runtime.
- **Relationships.** Consumed by Generation (instrumentation) and Coverage (schema); a change requires
  rebuild.
- **Lifecycle.** Chosen (or defaulted to none); editable; rebuild to apply.

### ExecutionConfiguration
- **Purpose.** How to run: host vs target, timeout, run options, backend selection.
- **Ownership.** Owned by the TestEnvironment.
- **Persistence.** **Persistent.**
- **Relationships.** Consumed by Execution (backend selection via the existing BackendManager).
- **Lifecycle.** Set/defaulted; editable; applies at next execution (no rebuild required unless it
  affects generation).

### UserCode
- **Purpose.** Hand-written stub bodies or setup code that the user injects into the harness. (VectorCAST
  user-code / custom stub analogue.)
- **Ownership.** Owned by the TestEnvironment; authored, never generated.
- **Persistence.** **Persistent.**
- **Relationships.** Referenced by StubConfiguration (a function may be "stubbed by user code"); compiled
  into the harness by Generation.
- **Lifecycle.** Authored on demand; survives rebuild; versioned with the definition.

### TestSuite
- **Purpose.** A named grouping of TestCases within an environment (organisation + selective execution).
- **Ownership.** Owned by the TestEnvironment.
- **Persistence.** **Persistent.**
- **Relationships.** `TestEnvironment 1──< N TestSuite 1──< N TestCase`.
- **Lifecycle.** Created as needed; long-lived.

### TestCase
- **Purpose.** One test: inputs, expected values, and stub expectations for a function under test.
- **Ownership.** Owned by a TestSuite (hence the environment). **Reuses the existing versioned TestCase
  model (M10)** — this object is not redesigned here.
- **Persistence.** **Persistent** (versioned + migratable). Its results are Runtime.
- **Relationships.** Bound to a Function (by identity, not source position, so it survives rebuild);
  references StubExpectations over stubbed functions.
- **Lifecycle.** Authored (manual, imported, or auto-generated by the Strategy/TestGen pipeline);
  executed; results attached at runtime; the case itself persists.

### Harness / Executable / Results / CoverageData / Reports (non-persistent objects)
- **Purpose.** The generated/runtime products of the definition.
- **Ownership.** Owned by the engine (Generation/Execution/Coverage/Reporting).
- **Persistence.** Harness & Executable **Generated**; Results & CoverageData **Runtime**; Reports
  **Runtime** (produced on demand).
- **Relationships.** Produced from the TestEnvironment definition; consumed by the user for review.
- **Lifecycle.** Regenerated/re-run on demand; disposable; never edited in place; never a source of truth.

## 2. Relationship diagram

```
TestProject (optional)
   │ 1..N
   ▼
TestEnvironment ───────────────────────────────────────────────┐
   ├─1─ CompilerConfiguration                                   │
   ├─1─ SearchList ───────────────┐                             │
   ├─N─ Unit (role: UUT/Stub/DontStub) ─┐                       │  reads (does not own)
   │        └─N─ Function (derived)      │                      ▼
   ├─1─ StubConfiguration ◄──── seeds ── DependencyGraph (DERIVED, engine-owned)
   ├─1─ CoverageConfiguration                                    ▲
   ├─1─ ExecutionConfiguration                                   │ produced by Analysis
   ├─N─ UserCode                                                 │
   └─N─ TestSuite ─N─ TestCase (reuse M10) ─N─ StubExpectation ──┘
                        │
                        ▼  (runtime)
                    Result / CoverageData / Report
```

## 3. Persistence classification (at a glance)

| Object | Category |
|---|---|
| TestProject, TestEnvironment (definition), CompilerConfiguration, SearchList, Unit role, StubConfiguration decisions, CoverageConfiguration setting, ExecutionConfiguration, UserCode, TestSuite, TestCase | **Persistent** |
| DependencyGraph, parsed Function/Unit contents, real-vs-stub classification, closure | **Derived** |
| Harness sources, Executable, stub bodies | **Generated** |
| Results, CoverageData, Reports, build/run markers | **Runtime** |

**Invariant.** Every arrow of ownership points from a Persistent object to the engine services; no
Derived/Generated/Runtime object is ever the parent (owner) of a Persistent one. This is the object-model
expression of the "nothing generated becomes truth" rule.
