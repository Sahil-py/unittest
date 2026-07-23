# Feature Comparison Matrix — VectorCAST vs CanDoIt

**Task 12.** Comparison table produced *after* the independent VectorCAST reverse-engineering
(Tasks 1–10). Status reflects CanDoIt as of the M4–M18A + Environment + RDL1/RDL2 milestones.
Confidence is about *our knowledge*, not about quality. Where the two tools differ in *kind* rather
than degree, the row says so rather than forcing a mapping (see *CanDoIt Compatibility Report.md*).

Legend — **Status:** Complete / Partial / Missing / *Different-by-design*. **Priority** is for
VectorCAST-compatibility only (Task 13 scope), not general roadmap.

| # | VectorCAST concept | Purpose | CanDoIt equivalent | Status | Complexity | Priority | Confidence |
|---|---|---|---|---|---|---|---|
| 1 | **Environment** (`.vce` + dir) as the atomic testable unit | Bundle one harness: units, stubs, compiler, coverage, tests | `cdi_project` + `EnvironmentModel` (partial), TestModel project | **Partial** | High | **P0** | High |
| 2 | **Environment script** (`.env`, declarative, SCM source-of-truth) | Small human-readable definition that regenerates everything | TestModel JSON + `EnvironmentModel` serialization (`CDIENV`) — but not a single unit-role+compiler+searchlist definition | **Partial** | Med | **P0** | Med |
| 3 | **Manage Project** (`.vcm`: compilers × testsuites × environments) | Orchestrate many environments/configs | `cdi_project` (single) + CompilerProfiles; no multi-env/testsuite tree | **Missing** | High | P2 | High |
| 4 | **Unit Under Test** role | Compilation unit compiled real + instrumented | CUT selection in Generation/TestGen | **Complete** | — | — | High |
| 5 | **Stubbed-dependent / SBF / don't-stub roles** (persistent, user-editable, per-unit & per-function) | User controls isolation boundary | `LinkagePolicy` (real vs stub TUs) — analysis-only, not persisted, not per-function-editable | **Partial** | Med | **P1** | High |
| 6 | **Dependency analysis** (Search-List symbol resolution, TU + function) | Discover real-able vs must-stub | M6 Analysis (call graph, external classification) + RDL1 `DependencyClosureBuilder` | **Complete** (engine) | — | P1 | High |
| 7 | **Dependency View** (tree, grouping, checkboxes, reason) | Present + edit the isolation boundary | M18A UI has no dependency tree; facts exist (`deps` export) | **Missing** (UI) | High | **P1** | High |
| 8 | **Prototype stubs** (from header when no definition) | Link unresolved externals | M7 stub generation + M6 external classification | **Complete** | — | — | High |
| 9 | **Generated stubs** (signature-based: counters, arg capture, configurable returns) | Test doubles | M7 stubs (call counters, param capture, configurable returns — verified) | **Complete** | — | — | High |
| 10 | **User / custom stub code** | Hand-written stub behaviour | Not a first-class persisted user-code block | **Missing** | Med | P2 | Med |
| 11 | **Compiler configuration** (`CCAST_.CFG` per environment) | Toolchain, flags, target type model | CompilerProfiles (Tasking/StandardC/GCC) + `CDI_HOST_GCC` seam; not a per-env saved config bound into the definition | **Partial** | Med | **P1** | High |
| 12 | **Coverage configuration** (kind: Stmt/Branch/MC/DC…) | Choose instrumentation | M13 Coverage (statement/branch/decision/condition) | **Partial** (engine strong; not a persisted per-env *setting*) | Med | P2 | High |
| 13 | **Harness generation** (deterministic from definition) | Produce buildable harness | M7 Generation — compiles + executes; RDL2 proved byte-deterministic | **Complete** | — | — | High |
| 14 | **Build** (compile+link, status via `UNITDATA.VCD`) | Make the executable | M17 Execution backends build the harness | **Complete** | — | — | High |
| 15 | **Execution** (host/target, pluggable) | Run harness, actual vs expected | M17 pluggable backends (Host-MSVC/GCC/TASKING) | **Complete** | — | — | High |
| 16 | **Test cases** (`.tst`, function-keyed, portable) | Persist inputs/expected/stub-expectations | M10 canonical versioned TestCase + JSON + migration | **Complete** (arguably richer) | — | — | High |
| 17 | **Oracles / expected values / pass-fail** | Decide correctness | M11 Oracle (golden/user/spec) + regression + history | **Complete** (richer) | — | — | High |
| 18 | **DataAPI** (query Units/Functions/Params/Globals/TestCases) | Programmatic model access | Flat C ABI (Engine API) + managed console harness | **Partial** | Med | P2 | Med |
| 19 | **Reports** (traceability, coverage, certification) | Evidence for standards | M16 Reporting (traceability matrix, cert report, schema v2) | **Complete** | — | — | High |
| 20 | **Test-case generation** (ATG / basis path) | Auto-produce tests | M8 Strategy + M9 TestGen + M14 Expansion + M15 Selection | **Complete** (richer) | — | — | High |
| 21 | **Environment reopen / regenerate** (definition survives, harness disposable) | Edit→rebuild loop | TestModel reload→render→run proven; but no single reopenable *environment definition* incl. unit roles + compiler + searchlist | **Partial** | Med | **P1** | Med |

## Roll-up (Task 12 headline form)

```
Concept                                   Status
--------------------------------------------------------------
Environment (atomic definition)           Partial
Environment script / persistence          Partial
Manage Project (multi-env)                Missing
Unit Under Test                           Complete
Stub configuration (persistent, editable) Partial
Dependency analysis (engine)              Complete
Dependency View (GUI)                     Missing
Prototype + generated stubs               Complete
User/custom stub code                     Missing
Compiler configuration (per-env)          Partial
Coverage configuration                    Partial
Harness generation                        Complete
Build                                      Complete
Execution (pluggable)                     Complete
Test cases (persistent)                   Complete
Oracles / verification                    Complete (richer)
DataAPI                                    Partial
Reports / certification                   Complete
Automatic test generation                 Complete (richer)
--------------------------------------------------------------
```

**Reading of the matrix (INFERENCE).** CanDoIt's *engine* (analysis, generation, execution, oracles,
coverage, reporting, test-gen) matches or exceeds VectorCAST. The gaps are concentrated in one place:
**the persistent, user-editable Environment as a first-class object** — its declarative definition
(unit roles + stub decisions + compiler config + search list as one saved, reopenable artefact), the
**Dependency View** that edits it, and the **multi-environment Project** that groups it. This is
consistent with the milestone history: CanDoIt built bottom-up from the compiler frontend; VectorCAST
is organised top-down around the Environment. Detailed in *CanDoIt Compatibility Report.md*.
