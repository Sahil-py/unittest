# M15 Verification-Aware Test Selection & Minimization — Progress Report

M15 reduces a generated test suite while **preserving verification value** — not merely reducing
the number of tests. A test is removed only when everything it verifies is already verified by the
tests that remain. Every removed test records **why**; every retained test records **why it was
kept**. Module: `native/Selection/` (an orchestrator over the frozen Strategy, TestModel,
Coverage, and a backend — no new architectural layer, mirroring M14).

## The core idea: score ranks, invariants gate
The keep/remove decision is governed by **preservation invariants**, and a transparent
**Verification Score** only decides *which* test best fills a given need. Selection may never:
- drop a **boundary / null-handling / error-path** test because another test reaches the same branch;
- reduce **statement / decision / branch / condition** coverage;
- leave any **requirement** without a linked test;
- drop an **oracle class/kind** that was represented;
- drop a concrete **regression baseline** (golden/user expected values) unless an exact duplicate is retained.

### Verification Score (reported for every test)
A weighted composite over six dimensions, each in `[0,1]`:

| Dimension | Meaning | Weight |
|---|---|---|
| Requirement importance | criticality of the linked requirement/category | +0.30 |
| Coverage contribution | fraction of the suite's coverage this test carries | +0.25 |
| Oracle strength | correctness (user/spec) > regression baseline (golden) > weak | +0.20 |
| Regression value | carries a concrete baseline that detects change | +0.15 |
| Execution cost | relative cost (inputs + stubs) | −0.05 |
| Duplicate behavioural value | footprint fully covered by others & not protected | −0.30 |

The score ranks candidates so the **best** test fills each need first; it never overrides an
invariant.

## Selection algorithm
1. **Measure** — render + run the full instrumented suite; capture per-test fired coverage ids and
   the aggregate. `coverage_before = summarize(plan, aggregate)`.
2. **Score** every test across the six dimensions.
3. **Select** (invariants gate, score ranks), in order:
   - **A. Forced** — keep all protected robustness categories; keep one test per distinct
     regression-baseline behaviour signature.
   - **B. Requirement coverage** — for each requirement not yet covered, keep the highest-scoring
     test that links it.
   - **C. Oracle diversity** — for each distinct oracle class/kind not yet present, keep the
     highest-scoring representative.
   - **D. Coverage preservation** — greedy set-cover: while any covered id is still uncovered by
     the kept set, add the highest-scoring test with the largest new contribution.
4. **Report & rewrite** — everything not kept is removed with a recorded reason; the project is
   rewritten to the retained set, re-run, and coverage/requirement/oracle/regression preservation
   are **re-verified** against the before-state.

## Validation (host backend)
| Scenario | Result |
|---|---|
| **Reduce + preserve** — `classify` strategy suite + 2 injected redundant tests | **11 → 8 tests** (−3); statement **100%→100%**, branch **100%→100%**; requirements **4→4**; oracle diversity preserved; **all boundary tests retained** |
| **Boundary protected** — an equivalence test duplicates a boundary test's branch | boundary count unchanged; coverage preserved (boundary never dropped for overlap) |
| **Regression baselines** — every test given a golden baseline | distinct baselines **7 → 7**, `regression_preserved = true` (only an exact behavioural duplicate dropped) |
| **No redundancy** — 3 hand-built tests, each a distinct branch/requirement/baseline | **3 → 3**, **0 removed** |

Both configs `/W4 /WX` clean; **2,975 tests pass**.

## Report contents (`SelectionResult`)
Original size · final size · coverage before/after (statement/decision/branch/condition) ·
requirement coverage before/after · oracle class/kind signatures before/after · regression
baselines before/after · the four preservation flags · **removed tests with reasons** · **retained
tests with why-kept and their Verification Score**.

## What "removed with a reason" looks like
> *redundant: coverage footprint fully covered by retained tests; requirement already satisfied by
> a retained test; oracle class 'StubDriven/None' already represented; not a boundary/robustness or
> regression-baseline test.*

## What "retained, explained" looks like
- *protected boundary test — never removed on branch-overlap grounds*
- *highest-value test satisfying requirement: …*
- *preserves oracle diversity (Automatic/Golden)*
- *covers N coverage point(s) no other retained test covers: {ids}*
- *carries a regression baseline (oracle Automatic/Golden)*

## Honest limits
- Coverage preservation is checked at the **fired-id** granularity the M13 instrumentor provides
  (statement/decision/branch/condition). MC/DC-independence preservation follows the same seam once
  M13's MC/DC increment lands.
- Selection operates per translation unit / per CUT project, consistent with the rest of the
  pipeline. Cross-CUT global minimization is a later concern.
- "Behavioural duplicate" uses inputs + recorded expected values as the signature; two tests with
  identical inputs and expected results are treated as interchangeable regression detectors.
- Validated on the host backend; the same selection drives any `IExecutionBackend` unchanged.
