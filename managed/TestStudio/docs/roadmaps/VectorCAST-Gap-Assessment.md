# Closing the five VectorCAST gaps — what it actually takes

**Question:** for the five things VectorCAST does that we don't, what is the work and how much
architectural change does it need?

**Answer: four of the five need no architectural change at all.** The capabilities exist; they are
not connected to each other or to the UI. One — constraint-driven test generation — is a genuine new
analysis layer.

**Method.** Every claim below references source read for this assessment, not recalled. Effort
estimates are the least reliable thing here and are marked as such.

---

## The headline finding

| Capability | Engine has it | Reachable from the product |
|---|---|---|
| Coverage instrumentation (statement/branch/decision/condition) | **Yes** — `native/Coverage`, M13 | **No — zero ABI entry points** (`grep -c "CDI_API.*coverage" candoit_abi.h` → **0**) |
| Explicit include paths + defines | **Yes** — `product::SearchList{source_dirs, include_dirs, defines}`, persisted and validated | **No** — Test Studio has no reference to `SearchList` or `TestEnvironment` at all |
| Per-environment compiler/coverage config | **Designed** — P2, assessed "small, additive, no engine change" | Not implemented |
| Product → Orchestrator → Engine composition | **Designed and frozen** — ADR-028 (P3 Stage 2), status Accepted | Not implemented |

We did not fail to build these. We built them and left them unwired.

---

## 1. Configuration provenance (WI-38) — **no architectural change**

**What exists.** `product::SearchList` already models `include_dirs` and `defines` explicitly, inside
`TestEnvironment`, with persistence (`test_environment_store.cpp`) and validation
(`test_environment_validation.cpp`, codes `CDI-CONFIG-00NN`). P0 is done. P2 adds
`CompilerConfiguration` (profile, flags, target model) and `CoverageConfiguration`; its own
implementation survey concludes **"small, additive… no session change and no engine change."**

**What is missing.** `WorkspaceLayout.Derive` in the managed layer infers include dirs by treating
every directory containing a header as a search path. Nothing consults `SearchList`, because the UI
has never been connected to the Product layer.

**Work:** implement P2 (already designed) → replace `WorkspaceLayout.Derive` with the environment's
`SearchList` → build an editor for it. **Architecture change: none.** This is plumbing plus UI.

**Risk:** low. The model, persistence and validation patterns are proven by P0/P1.

---

## 2. Coverage from instrumentation — **no architectural change; best value-to-effort of the five**

**What exists.** M13 `native/Coverage`: `PointKind{Statement, DecisionTrue, DecisionFalse,
ConditionTrue, ConditionFalse, Case}`, an instrumentor, a report model, and probes written in plain C
so they survive `ctc`. Proven to take a CUT to 100% statement/decision/branch, and it attaches to
`TestCase`.

**What is missing.** **No ABI surface whatsoever.** The whole subsystem is unreachable from managed
code, so the product cannot show a coverage number even though the engine can compute one.

**A naming problem that must be fixed with it.** `TestPlan::branches` is a *strategy heuristic* over
the AST. Coverage denominators must come from instrumentation. These are different numbers and they
currently share a word — which is exactly why the "31 vs 33" convention question arose at all.
VectorCAST does not have that ambiguity because its denominator is defined by instrumented code.
Rename or separate them at the same time as wiring, or the confusion becomes permanent.

**Work:** ABI entry points (append-only minor bump) → wire instrumentation into the execution path →
coverage UI. **Architecture change: none.**

---

## 3. Source display and navigation (WI-41) — **no change now; a small frontend change later**

**Root cause.** `Parser::new_decl` sets `d->span = tok().span` — one token, never extended. So a
function's span is ~1 byte, the plan's source slice is 1 byte, and the reported line anchors to the
opening brace instead of the signature.

**Two routes:**

- **Now, zero engine change:** the plan already carries `file` and a resolved `start_line`. The UI
  can open the file and slice from this function's start line to the next function's. That delivers
  most of the value immediately and needs no unfreeze.
- **Properly, later:** extend `Decl::span` to cover declarator through body-end during parsing. This
  is a **localized parser change**, not a redesign — but the frontend is frozen, and this is now the
  measured corpus defect that meets the stated bar for reopening it. That should be a deliberate
  decision.

---

## 4. Static local variables (WI-39) — **small, additive analysis change**

Block-scope `static`s have static storage duration and are global state for testing purposes.
`FunctionInfo::reads_globals` is documented as file-scope-only, so `xLastTime` in `prvSampleTimeNow`
is invisible — and the engine then reports the function as *deterministic*, which is false.

**Work:** register block-scope statics in the same global table with a scope qualifier; surface them
as settable/inspectable state. Touches `program_analyzer` and the global model. Additive; the field's
documented meaning widens, so every consumer needs an audit. **Architecture change: none.**

---

## 5. Constraint-driven / basis-path generation (WI-43 and beyond) — **the only real architectural addition**

This is the genuine gap. Our generation extracts constants from predicates and applies value
heuristics. VectorCAST's ATG drives *paths*.

Concretely, we cannot derive `xTriggerLevel < pxStreamBuffer->xLength` because the right-hand side is
not a constant — even though, after WI-35, both operands are now drivable. Producing that test needs
reasoning of the form "set `xLength = N`, then test `xTriggerLevel ∈ {N-1, N, N+1}`".

**What it needs** (analysis layers we do not have — we have 1–6):

| Layer | Purpose |
|---|---|
| 7 — def-use chains | which definition reaches this use |
| 8 — points-to | what a pointer may refer to |
| 9 — value / range propagation | the feasible interval of an expression at a point |
| 10 — path constraints + SMT | solve for inputs that reach a given path |

Layers 7–9 would already close WI-43 and much of the boundary work. Layer 10 is what basis-path
generation properly requires.

**This is a new module, and the estimate is months, not weeks.** It is also the one place where
"take reference from open source" is genuinely worth revisiting.

**A correction to prior research:** `vectorcast-research/Feature Comparison Matrix.md` row 20 rates
our automatic test generation **"Complete (richer)"**. This session's measurements contradict that.
Between the cast defect (WI-37), alias propagation (WI-35), mask combinations (WI-42) and this
constant-only limitation, the honest rating is **Partial**. That row should be downgraded.

---

## Summary

| # | Gap | Architectural change | Nature of the work |
|---|---|---|---|
| 1 | Configuration | **None** | Implement designed P2; wire UI to existing `SearchList`; editor |
| 2 | Coverage | **None** | ABI surface for existing M13; wire; UI; fix the metric naming |
| 3 | Source display | **None now** | UI-side slice from `file` + `start_line`; parser span fix later |
| 4 | Static locals | **None** | Additive analysis change + consumer audit |
| 5 | Path-driven generation | **Yes — new layers 7–10** | New analysis module; months |

**The strategic point.** Four of five gaps are unwired capability, not missing capability. The
distance to VectorCAST on those is integration work, and ADR-028 already froze the design that does
the wiring (Product → Orchestrator → Engine). Implementing P2 and P3 Stage 2 closes more of the gap
than any new engine feature would.

**Confidence.** High on what exists in our codebase (read for this assessment). **Medium on
VectorCAST's exact behaviour** — no installation is available, so competitor claims come from
`vectorcast-research/`, not from measurement. Effort estimates are the weakest content here; the
roadmap's own standing risk #4 applies.
