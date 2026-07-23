# Architecture Review — CAN Do It vs Commercial Unit-Test Tools; Roadmap to V1.0

Scope: capability (not UI) comparison against VectorCAST, Tessy, and LDRA; identification of
fundamentally missing capabilities (architectural vs incremental); answers to the six posed
questions; and a proposed, ordered roadmap from the current state to a Version 1.0 product.
No implementation code — recommendations, risks, trade-offs, milestone ordering.

---

## 1. Verdict up front

What exists today (M0–M9) is a **correct, measured front half of a unit-test tool**: it can take
real TASKING production source, understand it, analyse it, and emit a harness plus
requirement-traced tests that compile and execute. That is genuinely more than a prototype.

But measured against VectorCAST/Tessy/LDRA, the pipeline is **missing the half that makes a
unit-test tool a unit-test tool: the verification half.** Today a generated test proves "the CUT
runs without crashing on these inputs." A commercial tool proves "the CUT produces the *expected*
result, and here is the *coverage* it achieved, traced to *requirements*." The gap is not polish;
it is three or four whole subsystems.

Bluntly: we have built the **harness and the stimulus**. We have not built the **oracle**, the
**coverage feedback loop**, or the **test-asset persistence** that a real tool is organised
around.

---

## 2. Capability comparison (capability, not UI)

| Capability | VectorCAST / Tessy / LDRA | CAN Do It today |
|---|---|---|
| Parse target-compiler C (extensions) | Yes | **Yes** (100% of SAS_ECU) |
| Stub / driver generation | Yes | **Yes** (M7) |
| Harness compiles with target compiler | Yes (native) | **Partial** — GCC-compat (L1) only; native `ctc` (L2) unproven |
| Harness executes | Yes (host + target/sim) | **Host only** (M7.5) |
| Test-case data model (editable, persisted) | Yes (central) | **No** — tests are ephemeral generated C |
| Expected values / oracle (return, globals, out-params) | Yes (central) | **No** — execution/smoke only |
| Stub expectations (call count/args/order/return sequence) | Yes | **Partial** — count/args recorded; no expectations/sequencing |
| Coverage measurement (stmt/branch/MC-DC/call) | Yes | **No** — static CFG only, no instrumentation |
| Coverage-driven / automatic test generation | Yes (ATG/CTE) | **No** — enumerates drivable requirements |
| Regression / baseline comparison | Yes | **No** |
| Test selection / minimisation / RTS | Yes | **No** |
| Requirements traceability (to *external* reqs) | Yes | **Internal only** (test→strategy requirement) |
| Certification reports (DO-178C / ISO 26262) | Yes | **No** |
| Input modelling for structs/pointers/arrays | Yes (rich) | **Minimal** — scalars/enums/NULL; zero-init aggregates |
| Static analysis / MISRA | LDRA yes | **No** (Core reserves the category) |
| Project import (reconstruct build flags/includes) | Yes | **No** (harness uses discovered `-I` heuristics) |

The pattern: we match on **front-end and harness**, and are absent on **oracle, coverage,
verification, persistence, selection, and certification**.

---

## 3. Missing capabilities — architectural vs incremental

### Architectural (new subsystems — cannot be bolted on)
1. **Test-Case Model & Persistence.** A durable, editable representation of a test (inputs, stub
   setups, expected outputs, links) independent of the generated C. This is the "database" every
   other new subsystem reads and writes. Its absence is why everything downstream is ephemeral.
2. **Oracle Engine.** How an *expected* result is determined: record-and-replay baselines
   (regression oracle), user-specified expected values, and derivable invariants. Without it,
   tests cannot fail for the right reason.
3. **Verification Engine.** How *actual* is compared to *expected*: value comparison with float
   tolerance, global post-state checks, stub-expectation checking, and regression diffing across
   revisions. (Oracle and Verification are two faces of one concern; see §4.)
4. **Coverage Instrumentation & Measurement.** Instrument the CUT, run, collect statement/branch
   (then MC/DC) coverage, aggregate and report. Static CFG is not coverage.
5. **Coverage-Driven Test Generation (ATG).** Derive inputs that reach uncovered structures
   (constraint/path reasoning), guided by measured coverage — not enumerate everything.
6. **Test Selection & Minimisation.** Choose a minimal coverage/requirement-preserving subset;
   regression test selection on change.
7. **Requirements Traceability & Certification Reporting.** External-requirement linking and the
   DO-178C / ISO 26262 report artifacts the safety market requires.

### Incremental (extend existing subsystems)
- Native `ctc` build + target/simulator execution (Validation Level 2) — tooling/licensing.
- Stub return **sequencing** and call-**order** expectations — extends the M7.5 runtime.
- Richer **input modelling** (structs, arrays, pointer-to-valid-object graphs) — extends M9.
- Deeper **expression typing** (member/call resolution) — extends M5, lifts analysis %.
- **Whole-program / cross-TU** linking for indirect-call targets and integration tests.
- **Non-parameter boundary driving** (values that reach `obj->field > k` via setup) — partly
  architectural (needs constraint reasoning), partly incremental.

---

## 4. Direct answers to the six questions

**Q1. Is an Oracle Engine required before coverage optimization?**
**Yes.** Coverage optimisation reduces the *number* of tests while preserving coverage. If the
tests only prove "executes," you are optimising the size of a set of low-value checks. The Oracle
Engine is what makes each test *meaningful* (it can fail when behaviour is wrong); only then is
minimising the set worthwhile. Precise ordering: **Oracle + Coverage-measurement are both
prerequisites** to coverage-driven generation/optimisation — you need expected values to make
tests meaningful, and you need measurement to know what you're optimising. Optimising before
either is optimising noise.

**Q2. Should Coverage Strategy drive Test Generation rather than generating all available tests?**
**Yes — but not replace requirement-based generation; prioritise and bound it.** Today M9 emits
all drivable requirement values (16,606 tests), many redundant for coverage. Coverage should (a)
provide the **stopping criterion** ("stop when branch coverage target met"), and (b) **target**
generation at uncovered structures. BUT boundary/equivalence tests exist to find *faults*, and
boundary bugs live exactly at the boundary even when a neighbouring value already covers the
branch — so keep requirement-based tests for fault-finding and add coverage-driven tests to close
gaps, then minimise. The correct model is **requirement-based ∪ coverage-gap-closing, then
select** — which is what VectorCAST (ATG) and Tessy (CTE) effectively do.

**Q3. Should Test Selection become its own subsystem?**
**Yes, eventually — and design for it now.** Selection (minimal-set for a goal; regression test
selection on change) is distinct from generation and needs per-test coverage + requirement +
change-impact data. It must come **after** Oracle + Coverage (you cannot select without knowing
what each test achieves). Recommendation: make the **Test-Case Model record coverage and
requirement links from day one**, implement Selection as its own module later. Initially a
"select minimal covering set" mode can live inside generation; it graduates to a subsystem when
RTS and minimisation carry their weight.

**Q4. Should Verification become a dedicated module?**
**Yes — strongly.** Expected results, regression comparison, golden outputs, and stub
expectations are the defining behaviour of a unit-test tool and are entirely absent today.
Architecturally, treat **Oracle** (produces expectations) and **Verification** (consumes
expectations, compares, diffs regressions) as one subsystem with two roles, owning: expected-value
representation, actual capture, comparison (incl. float tolerance and aggregate/struct compare),
stub-expectation checking, baseline/golden management, and revision-to-revision regression
reporting. The M8 oracle *classification* already routes each function to how it will be verified;
this module is what acts on that.

---

## 5. Proposed roadmap to V1.0 (ordered)

Ordering is driven by dependency, not ambition: you cannot verify without expected values, cannot
optimise coverage without measuring it, cannot select without per-test coverage, and cannot
certify without all three.

**M10 — Test-Case Model & Persistence** *(architectural foundation, do first)*
Durable, editable test object: inputs (params/globals/stub setups), expected outputs, coverage
links, requirement links. Import/export, versioning. Decouples "a test" from "generated C."
- *Risk:* schema churn forces downstream rework. *Mitigation:* minimal but explicitly versioned;
  design the fields the next three milestones need before locking it.
- *Trade-off:* time spent on a data model that produces no visible tests yet — but everything
  after it depends on it.

**M11 — Oracle & Verification Engine** *(architectural, the central gap)*
Expected-value model (return, out-params, global post-state, stub call expectations); comparison
engine (float tolerance, aggregate compare); **record-and-replay baselines** for the
`AutomaticallyVerifiable` class; **stub-expectation** checking for `StubDriven`; user-assertion
authoring for `UserAssertionRequired`. Turns "runs" into "verifies," and enables regression.
- *Risk (the honest one):* an automatic oracle is a **regression oracle**, not a correctness
  oracle — it assumes the *current* code is correct. State this in the product; true correctness
  oracles need specs or user input. This bounds what "automatically verifiable" can promise.
- *Depends on:* M10.

**M12 — Coverage Instrumentation & Measurement** *(architectural)*
Source-level instrumentation (portable across `gcc` *and* `ctc`, unlike gcov) for statement and
branch coverage, then MC/DC; per-test and aggregate collection and reporting.
- *Trade-off:* source instrumentation (portable, survives `ctc`) vs compiler coverage (gcov,
  GCC-only). Choose **source instrumentation** — it is the only path that reaches Validation
  Level 2 and target execution.
- *Risk:* instrumentation must not perturb behaviour (volatile/timing); MC/DC with C
  short-circuit operators is subtle. *Mitigation:* stmt+branch first, MC/DC as a distinct step.
- *Depends on:* M7 (emission), M7.5 (execution). Can proceed in parallel with M11.

**M13 — Coverage-Driven / Automatic Test Generation** *(architectural + algorithmic — hardest)*
Close coverage gaps: reason about which inputs reach an uncovered branch/condition (bounded
concolic / constraint-lite, integer-focused), guided by M12 coverage; unify with M8/M9
requirement-based tests; iterate until the coverage goal is met.
- *Risk:* constraint/symbolic reasoning over C with pointers, aliasing, and loops is research-
  grade and can be unbounded. *Mitigation:* scope hard (bounded depth, integers first, always
  fall back to requirement-based + randomised inputs); never block on the solver.
- *Depends on:* M11 + M12.

**M14 — Test Selection & Minimisation** *(architectural)*
Minimal coverage/requirement-preserving subset; regression test selection on code change
(change-impact from the call graph + coverage).
- *Depends on:* M10 (persisted tests) + M12 (coverage per test). *Trade-off:* minimisation can
  drop fault-revealing boundary tests — weight requirement-linked tests as non-droppable.

**M15 — Requirements Traceability & Certification Reporting** *(architectural for the market)*
External-requirement import/linking, traceability matrices, and DO-178C / ISO 26262 coverage and
verification report artifacts. This is what makes the tool *sellable* into the safety-critical
domain this ECU lives in.
- *Depends on:* M11 + M12 (there is nothing to certify without verification + coverage).

**M16 — Native TASKING Integration (Validation Level 2) + Target Execution** *(integration)*
Build/run the generated harness with licensed `ctc.exe`; execute on target/simulator via a
debugger probe. Fold any `ctc`-vs-`gcc` divergences back into the profile-driven generation.
- *Risk:* host-captured oracle values may diverge from target (volatile/SFR/interrupt, and
  timing); certification wants *target* execution. *Mitigation:* make execution back-end pluggable
  (host now, target later); flag oracle values by capture environment.
- *Gated on:* licensed `ctc` — no licence bypass (standing constraint).

**Cross-cutting (fold in continuously):** richer input modelling (M9+), stub sequencing (M7.5+),
deeper semantic typing (M5+), project import (reconstruct real `-I`/flags), and — as a separate
product track — MISRA/static analysis (Core already reserves the diagnostic category).

### Ordering rationale (one line)
Persist → Verify (Oracle) → Measure (Coverage) → Generate-to-goal (ATG) → Select → Certify →
Target-execute. Each step is a hard prerequisite of the next.

---

## 6. Principal risks and trade-offs (consolidated)

- **The oracle bootstrapping problem.** Without a reference, "expected" comes from
  record-and-replay (regression, assumes-current-correct) or the user. Be explicit that automatic
  oracles catch *regressions*, not *specification violations*. This is the single most important
  honesty point in the product.
- **Coverage on the native compiler.** Only source instrumentation reaches `ctc` and the target;
  commit to it early even though it is more work than gcov.
- **ATG is unbounded if unscoped.** Treat it as best-effort gap-closing over a bounded integer
  domain with guaranteed fallbacks, never as a complete solver.
- **Host ≠ target.** Functional host execution is a strong development signal but not a
  certification signal; keep the execution back-end pluggable and label oracle provenance.
- **Data-model lock-in.** The Test-Case Model touches every later milestone; version it and
  design it against M11–M14's needs before freezing.
- **Non-scalar inputs.** Real ECU functions consume structs and pointer graphs; zero-init limits
  test value. Input modelling is a large, ongoing incremental investment, not a one-off.
- **Frozen Core/Frontend discipline is correct** but Oracle/typed-expected-values will pressure
  the semantic layer to expose more precise types; plan additive, sanctioned extensions rather
  than reopening frozen modules ad hoc.

---

## 7. Definition of V1.0

A credible commercial unit-test tool for the TASKING TriCore domain is V1.0 when it can, without
manual C editing:
1. Persist and edit test cases (inputs, stub setups, expected outputs).
2. Verify behaviour: expected return / out-params / global post-state, and stub expectations,
   with regression baselines.
3. Measure statement + branch coverage (MC/DC available) via source instrumentation.
4. Generate tests **to a coverage goal**, combining requirement-based and coverage-gap tests,
   then select a minimal meaningful set.
5. Produce test, coverage, and requirement-traceability reports.
6. Build and run with the **native TASKING compiler** (Validation Level 2) and execute on host
   now / target later through a pluggable back-end.
7. Model the common input shapes (scalars, enums, pointers-to-objects, simple structs) well
   enough for meaningful tests on real ECU functions.

Everything through M9 is the foundation for exactly this. The nearest, highest-leverage next step
is **M10 + M11 (persistence + oracle/verification)**: it converts the whole pipeline's output from
"runs" to "verifies," which is the difference between a harness generator and a unit-test tool.
