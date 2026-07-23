# Architecture Freeze & Roadmap Validation (pre-M10)

Purpose: freeze the M0–M9 architecture, validate that remaining milestones are ordered by
product dependency (not ambition), and finalise a Version 1.0 roadmap. This is a design review.
No implementation code.

======================================================================
## Part 1 — Architecture Freeze
======================================================================

The following are FROZEN. Change only on a proven critical defect (governance G1). Future
milestones EXTEND these; they do not reopen them.

### 1.1 Stable modules
| Module | Role | Status |
|---|---|---|
| Core | arena, diagnostics, hashing, source locations, status/result, ABI primitives | frozen |
| Profile | `CompilerProfile` + `TASKINGProfile`, ABI resolution, layout rules, KB | frozen |
| Frontend | SourceManager, Lexer, Preprocessor, Parser, AST | frozen (100% corpus parse) |
| Semantic | SemanticModel (Symbol/Scope), Analyzer | frozen |
| Analysis | ProgramModel (call graph, CFG, globals R/W, externals), ProgramAnalyzer | frozen |
| Generation | c_printer, HarnessGenerator, runtime header | frozen |
| Strategy | TestPlan, TestRequirement, StrategyEngine, OracleClass | frozen |
| TestGen | GeneratedTest, TestSuite, TestGenerator | frozen |

### 1.2 Stable interfaces (contracts other code may rely on)
- **Flat C ABI** (`candoit_abi.h`): size-prefixed, version-handshaked engine boundary. THE
  boundary to the C# app. Extend by adding new exported functions, never by changing existing
  struct layouts.
- **`CompilerProfile`**: `resolve_abi(caps)`, `layout_rules()`, `layout_strategy_id()`,
  `find_keyword/type/attribute/intrinsic/pragma`, `predefined_macros()`. The single door for
  compiler-specific knowledge (ADR-002).
- **`ILayoutStrategy`**, **`IValidationBackend`**, **`IProbeGenerator`**: plug-in seams for
  layout and compiler validation (the `ctc` backend slots in here with no engine change).
- **Frontend**: `Token`/`TokenKind`, the AST node set (`Decl/Stmt/Expr/Type/Attr`), and the
  additive `Type::implicit`/`Type::resolved` slots.
- **Semantic**: `Symbol`/`Scope` (two namespaces), `SemanticModel` bindings side-tables.
- **Analysis**: `FunctionInfo`, `CallSite`, `Cfg`/`BasicBlock`, `External`.
- **Strategy**: `TestPlan`, `TestRequirement` (incl. `target`/`values`), `OracleClass`,
  `TestCategory`.
- **TestGen**: `GeneratedTest`, `TestSuite`; the harness hook points `CDI_CONFIG_SECTION` /
  `CDI_ASSERT_SECTION` and the runtime API (`cdi_set_return`, `cdi_call_count`, `cdi_assert`,
  `cdi_reset`, `cdi_report`).

### 1.3 Stable data models
AST; SemanticModel; ProgramModel; LayoutRules / ResolvedAbiModel / BuildCapabilities; TestPlan;
GeneratedTest / TestSuite. These are the vocabulary the next milestones consume.

### 1.4 Known extension points (where M10+ attaches — no core change needed)
- New compilers → new `CompilerProfile` (+ `IValidationBackend`, `ILayoutStrategy`).
- Compiler validation → `IValidationBackend` (the `ctc` gate).
- Test inputs/values → `TestRequirement.target`/`values`.
- Test configuration/assertions → harness `CDI_CONFIG_SECTION`/`CDI_ASSERT_SECTION` + runtime.
- Oracle routing → `OracleClass` already tags each function's verification path.
- Additive typed metadata → side-tables (as Semantic/Analysis already do), never new AST fields.

### 1.5 Known technical debt (accepted, tracked)
1. Parser builds **approximate declarator types** (function-pointer fidelity); consumers cope,
   generation never blocks (0 unsupported).
2. `type_of` is **best-effort** → member/call resolution ~75% (not 100%).
3. Indirect-call candidate resolution is **TU-local** (~8%); whole-program deferred.
4. Stub parameter recording covers **scalar/pointer only**.
5. Debug full-suite run ~9 min — **6+ sequential corpus sweeps re-preprocess redundantly**; a
   shared parsed-corpus fixture would fix it (test-infra debt, not product).
6. Corpus include paths come from **heuristic directory discovery**, not real project import.
7. Generation "completeness" is measured (100%); **full-corpus compilation** is not (needs a
   transitive type emitter).

### 1.6 Known limitations (capability gaps, by design at this stage)
- No oracle, coverage, persistence, selection, certification (the M10+ scope).
- Minimal **non-scalar input modelling** (structs/pointer graphs zero-init only).
- No **external requirements** model.
- No MISRA / static analysis (Core reserves the diagnostic category).

### 1.7 Risks intentionally deferred
- **Native `ctc` acceptance (Validation Level 2)** — license-gated; no bypass.
- **Target / simulator execution** — host only today.
- **Whole-program / cross-TU** analysis.
- **Symbolic/constraint ATG completeness** and **full MC/DC**.

**Freeze conclusion:** no critical architectural defect found. The pipeline is stable and its
extension points are sufficient for M10+ without new *core* modules. New modules ARE justified
only for genuinely new concerns (persistence, oracle, coverage) — see Part 3.

======================================================================
## Part 2 — Roadmap Validation (categorisation)
======================================================================

### A. New subsystems (genuinely new concerns — justified new modules)
- **Test-Case Model & Persistence** — a durable asset store; nothing today persists tests.
- **Oracle & Verification Engine** — expected values + comparison + regression; absent today.
- **Coverage Instrumentation & Measurement** — instrument/run/collect; static CFG is not it.
- **Execution Backend abstraction** — a seam so the engine is runner-independent.
- **Public Engine API / ABI Facade** — expose the pipeline through the flat C ABI to the app.
- **Requirements Import & Management** — external requirement source for traceability.

### B. Extensions to existing subsystems (no new module)
- Native `ctc` validation → `IValidationBackend` + Generation (compat) — extension, not redesign.
- Coverage-driven generation → extends Strategy + TestGen with a coverage feedback loop.
- Test selection/minimisation → consumes coverage + TestCase model; a thin new module or a
  TestGen mode.
- Richer input modelling → extends TestGen + c_printer.
- Deeper expression typing → extends Semantic (lifts member/call %).
- Stub sequencing / call-order expectations → extends the runtime + Oracle.

### C. Nice-to-have (post-V1.0 unless a customer forces it)
- MISRA / static-analysis track (separate product line; category reserved).
- Simulator / on-target execution backends (beyond host + native-compile).
- Full symbolic ATG; classification-tree input design; combinatorial data.
- Whole-program integration testing.

======================================================================
## Part 3 — Version 1.0 Roadmap (challenged & finalised)
======================================================================

The proposed M10–M18 is **directionally correct**. Four substantive changes improve dependency
correctness; the rest is confirmed with scope notes.

### Change 1 (structural): pull the **Execution Backend interface** forward — it is a prerequisite of M11, not M17.
M11 (oracle record/replay), M13 (coverage collection) and M14 (ATG feedback) all *execute*
tests. If execution stays hard-coded to host MSVC until M17, those three milestones are built on
a concrete runner and refactored later — avoidable churn on the most valuable subsystems.
**Split M17:** the *interface* (`IExecutionBackend`, with a Host/MSVC implementation) becomes a
foundational milestone alongside M10; the *additional implementations* (GCC, native-`ctc`-run,
target, simulator) remain a late/ongoing milestone. This is exactly what makes the engine
"backend-independent," and it must exist before anything runs a test programmatically.

### Change 2 (ordering nuance): treat **M12 Native TASKING Validation** as an early *parallel de-risking gate*, not a blocking milestone.
Dependency-wise `ctc` validation should precede M13 (coverage instrumentation "must survive
`ctc`") — you want to know `ctc` accepts generated code before building instrumentation that also
must pass `ctc`. Availability-wise it is license-blocked. Resolution: run M12 **in parallel with
M10/M11 as soon as a license exists**; it must **not block M11** (oracle needs no `ctc`); and it
**gates M13** — if still blocked, M13 proceeds under a documented "`ctc`-safety design
constraint" (conservative source instrumentation) and is validated retroactively. Do not let a
license blocker stall the oracle work, which is the highest-value item.

### Change 3 (gap): add a **Public Engine API / ABI Facade** track, culminating before M18.
M18 (UI integration) presumes the C# app can drive generate-plan / generate-tests / execute /
coverage / report. Today M4–M9 are internal C++ libs with **no unified ABI surface** (only M0's
engine shell exists). The flat C ABI is the project's founding premise; exposing the pipeline
through it is architectural glue that should be **built incrementally as each capability
stabilises** and consolidated just before M18 — not discovered at M18.

### Change 4 (gap): make **Requirements Import & Management** explicit.
The TestCase model has "requirement links," and M16 reports "requirement traceability" — but no
milestone *imports/owns* external requirements. For automotive (ISO 26262) this is essential.
Fold a lightweight **Requirements model** into M10 (schema) and an **import/report** capability
into M16; call it out so links point at real requirements, not a placeholder.

### Confirmed milestones with scope notes
- **M10 Test-Case Model & Persistence** — KEEP FIRST. Define (but leave unpopulated) the
  coverage/oracle/execution-history/version fields so later milestones fill them without schema
  churn. Decide the **serialisation format + versioning** now (it crosses the C#/native ABI).
  Generated C becomes a *rendering* of a TestCase — correct and central.
- **M11 Oracle & Verification** — KEEP SECOND (after the execution interface). The
  **Regression-oracle ≠ Correctness-oracle** distinction is essential and correct; state it in
  the product. "Specification oracle" = user-provided expected values tied to a requirement (not
  formal-spec synthesis) for V1.0.
- **M13 Source-Level Coverage** — KEEP. Statement + branch + decision for the V1.0 core; **MC/DC
  scoped by target ASIL** (required for ASIL-D claims, a fast-follow otherwise). Source
  instrumentation is the right choice (only path that survives `ctc`/target).
- **M14 Coverage-Driven Generation** — KEEP but **scope for V1.0**: coverage as the stopping
  criterion + pragmatic gap-closing (requirement-based ∪ randomised ∪ simple targeting). **Full
  symbolic/constraint ATG is post-V1.0** — it is research-grade and must never block the release.
- **M15 Test Selection & Minimisation** — KEEP; **basic dedup/selection in V1.0** (16k redundant
  tests hurt usability), **optimal minimisation + regression-test-selection post-V1.0**.
  Requirement-linked and boundary tests are non-droppable.
- **M16 Certification & Reporting** — KEEP; depends on M11+M13(+M15). Include requirement
  traceability (Change 4), results, coverage, stub report, **oracle provenance** (which oracle
  produced each expected value, and its capture environment), regression history.
- **M17 Execution Backend implementations** — RESCOPED (Change 1): interface moved early; this is
  now "add GCC / native-`ctc`-run / target / simulator backends," mostly post-V1.0 (host +
  native-compile suffice for V1.0).
- **M18 CanDoIt UI Integration** — KEEP LAST, preceded by the ABI facade (Change 3).

### Final ordered roadmap (V1.0 line above the fold)
```
M10  Test-Case Model & Persistence            [new] depends: M9        → all later
M10b Execution Backend INTERFACE (Host impl)  [new] depends: M7.5      → M11,M13,M14
M11  Oracle & Verification Engine             [new] depends: M10,M10b   → M14,M15,M16
M12  Native TASKING Validation (parallel gate)[ext] depends: M7 (+lic)  → gates M13
M13  Source-Level Coverage Instrumentation    [new] depends: M12*/M10b  → M14,M15,M16
M14  Coverage-Driven Generation (scoped)      [ext] depends: M11,M13    → M15,M16
M15  Test Selection & Minimisation (basic)    [ext] depends: M13,M10    → M16
M16  Certification & Reporting (+reqs import)  [new] depends: M11,M13,M15→ M18
  --- V1.0 candidate line ---
M17  Additional Execution Backends            [ext] depends: M10b       → target/sim
M18  CanDoIt UI Integration (+ABI facade)      [new] depends: all        → product
```
`M12*`: if license-blocked, M13 proceeds under the documented `ctc`-safety constraint.

======================================================================
## Part 4 — Design Review Summary
======================================================================

**Merged/split/reordered/removed:**
- **Split M17** → Execution-Backend *interface* (early, foundational) + *implementations* (late).
  Reason: oracle/coverage/ATG all execute; the seam must precede them.
- **Reordered M12** → early *parallel* de-risking gate, non-blocking for M11, gating M13.
  Reason: license blocker must not stall the highest-value work; instrumentation must be `ctc`-safe.
- **Added: Public Engine API / ABI Facade** (pre-M18) and **Requirements Import** (into M10/M16).
  Reason: UI integration and cert traceability both presume these; neither existed in the plan.
- **Scoped M14/M15/M13-MCDC** for V1.0 vs post-V1.0. Reason: dependency correctness over ambition
  — ship a verifying, coverage-measuring, reporting tool; defer research-grade ATG and optimal
  minimisation.

**Kept out of V1.0 (justified):** full symbolic ATG, optimal minimisation + RTS, on-target/
simulator backends, MC/DC beyond target ASIL, MISRA/static analysis, whole-program integration
testing, rich classification-tree input design.

**Missing subsystem justified for addition:** Execution-Backend interface (Change 1), ABI facade
(Change 3), Requirements Import (Change 4). Input-modelling (structs/pointers) is elevated from
"nice-to-have" to a **tracked V1.0 extension** because real ECU functions take aggregates and
pointer graphs; zero-init limits real-world value.

**Bottom line:** the architecture is sound and frozen; the roadmap is directionally right. The
one ordering error worth fixing before coding M10 is the **execution-backend seam** (pull it
forward), and the two gaps worth naming now are the **ABI facade** and **requirements import**.
With those folded in, begin M10: the Test-Case Model, designed against the field needs of
M11–M16 so its schema does not churn.
