# CanDoIt — Product Workflow

**Task 4.** The complete end-user workflow, described from the user's perspective and **independent of
implementation**. It mirrors the workflow VectorCAST engineers already know (see
*../vectorcast-research/Environment Lifecycle.md*) so the product is familiar. Reference:
*Canonical Architecture.md*.

Each step notes: **user action**, what the system does, and whether the step is **Mandatory /
Optional / Automatic**.

---

## 1. The primary workflow

```
Open / Create Project        (Optional)
        ↓
Open / Create Environment    (Mandatory)
        ↓
Configure Environment        (Mandatory — compiler, search list, units)
        ↓
Analyze                      (Automatic — dependencies discovered)
        ↓
Edit Stub Decisions          (Optional — defaulted isolation-first)
        ↓
Configure Coverage           (Optional)
        ↓
Generate                     (Mandatory — harness produced from the definition)
        ↓
Build                        (Mandatory — harness compiled + linked)
        ↓
Author / Generate Tests      (Mandatory to get results)
        ↓
Execute                      (Mandatory to get results)
        ↓
Review Results & Coverage    (Optional but expected)
        ↓
Save                         (Automatic — the definition is the source of truth)
        ↓
Reopen → Modify → Regenerate → Re-execute   (the ongoing loop)
```

## 2. Step detail

### Open / Create Project — *Optional*
- **User:** open an existing project, or start one; or skip and work with a single environment.
- **System:** loads/creates the project container that groups environments (and, later, compilers and
  testsuites). Nothing about a specific harness is decided here.
- **Why optional:** an Environment can be created, built, and run stand-alone; the Project is
  organisational scaffolding.

### Open / Create Environment — *Mandatory*
- **User:** name the environment; pick a compiler template.
- **System:** creates the declarative TestEnvironment definition (empty but valid). This is the object
  everything else configures.

### Configure Environment — *Mandatory*
- **User:** set the **compiler configuration** (bound to this environment), the **search list** (source
  dirs, include paths, defines), and select the **Units Under Test**.
- **System:** stores these as persistent intent. No harness yet.
- **Why mandatory:** without a compiler, a search list, and at least one UUT, there is nothing to build
  or test.

### Analyze — *Automatic*
- **User:** nothing (may be triggered explicitly, but requires no decisions).
- **System:** parses the UUTs against the search list, resolves symbols, and produces the **dependency
  graph** — classifying each referenced symbol as *resolvable* (a real-able dependent) or *prototype-only*
  (must-stub). This is **derived** data; it is not persisted as truth.

### Edit Stub Decisions — *Optional (defaulted)*
- **User:** in the Dependency View, accept the default isolation or override it — stub/unstub a unit,
  stub an individual function (SBF), mark a unit don't-stub, or make a dependent real.
- **System:** the default is **isolation-first** (UUT real, dependents stubbed), seeded by the linkage
  policy's proposal; the user's edits become the persisted StubConfiguration. Editing marks the
  environment as needing regeneration.
- **Why optional:** the default is usable as-is; overriding is for tuning the isolation boundary.

### Configure Coverage — *Optional*
- **User:** choose a coverage kind (Statement / Branch / Decision / Condition / MC-DC / …) or none;
  optionally mark exclusions.
- **System:** stores the setting; it will change instrumentation at generation and must be applied by
  rebuild.

### Generate — *Mandatory*
- **User:** trigger generation (often folded into "Build").
- **System:** the generator, a **pure function of the definition + facts**, emits the harness: driver,
  stubs (prototype/generated/user), instrumentation. Nothing is decided here — Generation only consumes
  the stored decisions.

### Build — *Mandatory*
- **User:** "Build".
- **System:** compiles and links the harness into an executable using the environment's compiler
  configuration; records a build-status marker. A changed build-affecting setting since the last build
  means this step must be re-run.

### Author / Generate Tests — *Mandatory to get results*
- **User:** enter test cases (inputs, expected values, stub expectations), import them, or invoke
  automatic generation.
- **System:** stores test cases in the (versioned) test model, bound to functions by identity so they
  survive rebuilds. Auto-generation uses the strategy/expansion pipeline.

### Execute — *Mandatory to get results*
- **User:** "Execute" (optionally a subset/suite).
- **System:** runs the built harness on the selected backend with isolation/timeouts; produces per-test
  results and, if instrumented, coverage data. Both are **runtime** data.

### Review Results & Coverage — *Optional but expected*
- **User:** inspect pass/fail, oracle verdicts, coverage, and reports.
- **System:** the oracle decides correctness (and regression vs. new failure); reporting presents
  results, coverage, and traceability. Consumers only — no state is changed.

### Save — *Automatic*
- **User:** nothing special.
- **System:** the persistent definition (project, environment, decisions, user code, test cases) is the
  continuously-maintained source of truth under SCM. Harness, executable, results, and coverage are
  **not** saved as truth — they are regenerable.

### Reopen → Modify → Regenerate → Re-execute — *the loop*
- **User:** reopen the environment; change units, stub decisions, compiler, coverage, or tests;
  regenerate; re-run.
- **System:** reload is deterministic from the definition; on-disk results are reused until a rebuild;
  because the generator is deterministic, the same definition yields the same harness. Test cases persist
  across the rebuild.

## 3. Decision summary

| Step | Classification | Note |
|---|---|---|
| Open/Create Project | **Optional** | organisational only |
| Open/Create Environment | **Mandatory** | the object everything configures |
| Configure (compiler / search list / UUTs) | **Mandatory** | required inputs to analysis & build |
| Analyze | **Automatic** | no user decisions |
| Edit Stub Decisions | **Optional** | isolation-first default is usable |
| Configure Coverage | **Optional** | none is a valid choice |
| Generate | **Mandatory** | pure function of the definition |
| Build | **Mandatory** | nothing runs unbuilt |
| Author/Generate Tests | **Mandatory for results** | manual, import, or auto |
| Execute | **Mandatory for results** | — |
| Review | **Optional** | expected in practice |
| Save | **Automatic** | definition is the source of truth |
| Regenerate after a change | **Conditional-mandatory** | whenever a build-affecting setting changes |

## 4. Workflow invariants

- **Familiarity:** the mandatory path (create env → configure → analyze → generate → build → test →
  execute) is the VectorCAST path; a VectorCAST user needs no retraining for the core loop.
- **Isolation-first default:** a user who edits nothing gets an isolated harness (UUT real, dependents
  stubbed), matching VectorCAST and ADR-027's measured recommendation.
- **The definition is always the truth:** every step either edits the persistent definition or reads a
  regenerable product of it. No step requires the user to hand-edit a generated artifact.
- **Optional overlays never intrude:** the enhancements in *../vectorcast-research/Recommended
  Architecture.md* Part B (impact estimation, recommendations, one-click environment, health checks) are
  reachable *only* when the user asks for them; the primary workflow above is complete without any of
  them.
