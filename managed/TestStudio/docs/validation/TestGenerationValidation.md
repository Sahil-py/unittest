# Test Generation — Algorithm Validation

Phase 0. Validates that generated tests are **logically correct**, not merely that they compile and
execute. Every observation cites a source location or a generated artifact.

**Method per function:** locate by search → read implementation → derive expectations manually →
run the generator → compare → record. One function per review cycle; work stops for human approval
before the next target.

---

## VAL-01 — `vListInsert`

**File:** `FreeRTOS-Kernel-main/list.c:139` (located by `grep -rn "^void vListInsert"`, not assumed)
**Signature:** `void vListInsert( List_t * const pxList, ListItem_t * const pxNewListItem )`
**Status:** `AWAITING HUMAN REVIEW`

### Manual Analysis (human reference, derived before running the generator)

**Inputs**
| Parameter | Type | Notes |
|---|---|---|
| `pxList` | `List_t * const` | dereferenced at `list.c:161`, `:192` — no NULL guard |
| `pxNewListItem` | `ListItem_t * const` | dereferenced at **`list.c:143`**, before any check |

**Implicit input:** `pxNewListItem->xItemValue`, read at `:143`. This is the **true driver of
control flow**, not either pointer.

**Branches**
1. `list.c:161` — `if( xValueOfInsertion == portMAX_DELAY )`
   - **true:** `pxIterator = pxList->xListEnd.pxPrevious` (`:163`) — insert at back, no iteration
   - **false:** enter the sort loop (`:192`)
2. `list.c:192` — loop guard `pxIterator->pxNext->xItemValue <= xValueOfInsertion`

**Boundaries** (from `:161` and `:192`)
- `xItemValue == portMAX_DELAY` — the explicit special case
- `xItemValue == portMAX_DELAY - 1` — just below, must take the loop path
- `xItemValue == 0` — minimum, sorts first
- Values equal to an existing item's — comment at `:152-158` states the new item must be placed
  **after** an equal-valued one; this is documented behaviour and warrants a test

**Loop behaviour** (`:192`)
- 0 iterations — inserting into an empty list
- 1 iteration
- many iterations
- **Non-termination hazard:** the comment at `:158-160` states that if `xItemValue` equals the back
  marker the loop would not end — which is *why* branch 1 exists. A test proving the guard works is
  the single most valuable test for this function.

**Defensive checks**
- `listTEST_LIST_INTEGRITY` / `listTEST_LIST_ITEM_INTEGRITY` (`:150-151`) — compile to nothing
  unless `configUSE_LIST_DATA_INTEGRITY_CHECK_BYTES` is set. Not active in our configuration.
- **No NULL check on either pointer.** Passing NULL is undefined behaviour, not a defensive path.

**Preconditions**
- `pxList` must be initialised (`vListInitialise`) — `xListEnd` links must be valid
- `pxNewListItem` must be initialised (`vListInitialiseItem`)

**Human-expected test set (10)**

| # | Scenario | Justified by |
|---|---|---|
| 1 | `xItemValue == portMAX_DELAY` → back-insert path | `:161` true |
| 2 | `xItemValue == portMAX_DELAY - 1` → loop path | `:161` false, boundary |
| 3 | `xItemValue == 0` → sorts first | `:192` minimum |
| 4 | insert into empty list → 0 iterations | `:192` |
| 5 | insert into 1-item list → 1 iteration | `:192` |
| 6 | insert into many-item list → many iterations | `:192` |
| 7 | equal value → placed **after** existing | `:152-158` documented |
| 8 | list `uxNumberOfItems` incremented | post-state |
| 9 | `pxContainer` set to `pxList` | post-state |
| 10 | link integrity: next/prev consistent after insert | `:203-206` |

### Generated Tests

Generator reports: `branches=1 loops=1 switches=0`, **2 arguments**, **5 requirements**, 5 tests.

| Requirement | Category | Target | Drivable |
|---|---|---|---|
| null and valid-pointer cases for `pxList` | null-handling | `pxList` | yes |
| null and valid-pointer cases for `pxNewListItem` | null-handling | `pxNewListItem` | yes |
| if condition (both outcomes) | branch | — | **NOT drivable** |
| loop condition (both outcomes) | branch | — | **NOT drivable** |
| for-loop iteration counts (0, 1, many) | loop | — | **NOT drivable** |

### Comparison

**Correctly identified (no false positives in reasoning):**
- Both branches found (`:161`, `:192`) — `branches=1 loops=1` matches the source exactly.
- Loop identified, with the correct 0/1/many intent.
- Every requirement carries a `why` that a human reviewer can check.
- **Drivability is reported honestly.** The engine states it cannot drive the branch and loop
  requirements rather than emitting a test and implying coverage. This is the single most important
  correct behaviour observed.

**Missing (false negatives) — 7 of 10 expected scenarios:**

| Missing | Root cause |
|---|---|
| `portMAX_DELAY` boundary (#1, #2) | **The branch predicate reads `pxNewListItem->xItemValue` — a struct member reached through a pointer. The generator's boundary strategy operates on scalar parameters only, so the value driving both branches is invisible to it.** |
| `xItemValue == 0` (#3) | same |
| Loop counts 0 / 1 / many (#4–6) | requires constructing lists of differing length — object-graph construction |
| Equal-value ordering (#7) | requires a pre-populated list |
| Post-state assertions (#8–10) | no expected values at generation time (`OracleKind::None`) |

**Unexpected / questionable tests:**

- **Both null-handling requirements are of doubtful value here.** `vListInsert` has *no* NULL
  guard; `pxNewListItem` is dereferenced at `:143` before anything else. Passing NULL is undefined
  behaviour, not a defensive path being tested. The generated test does not verify a specification —
  it verifies that undefined behaviour happens not to fault.
  **This is the same class of defect already proven for `uxListRemove`, which reports 3/3 pass while
  writing through an uninitialised `ListItem_t`.**

### Algorithm Evaluation

| Algorithm | Verdict | Evidence |
|---|---|---|
| **Branch detection** | **Correct** | `branches=1 loops=1` matches `:161` and `:192` exactly |
| **Loop strategy** | **Correct intent, cannot execute** | 0/1/many is right; reports NOT drivable rather than faking it |
| **Boundary strategy** | **Incomplete — significant** | Operates on scalar parameters. Blind to `ptr->member` predicates, which is where this function's entire control flow lives |
| **Null-pointer strategy** | **Over-applies** | Applied to every pointer parameter regardless of whether a NULL guard exists. Produces UB-exercising tests presented as null-handling |
| **Drivability reporting** | **Correct and valuable** | Honest "NOT drivable" instead of a smoke test implying coverage |
| **Oracle classification** | **Correct** | `Automatic/None` with a stated reason; no expected values claimed before recording |

### Observations

1. **The engine's reasoning is sound; its reach is narrow.** It found both branches and stated
   honestly what it could not drive. It is not producing *wrong* analysis — it is producing
   *incomplete* input generation.
2. **The dominant limitation traces to one root cause:** values reached through pointers
   (`ptr->member`) are invisible to the value strategies. This is the same gap as roadmap **WI-08
   (Parameter Tree)**, now with independent evidence from a second direction.
3. **Null-handling on unguarded pointers is a correctness problem, not a coverage gain.** A test
   that passes by not faulting is not verification — established already for `uxListRemove`.

### Recommended Improvements → new roadmap work items

| New WI | Problem | Impact | Priority |
|---|---|---|---|
| **WI-32 — Member-aware boundary strategy** | Boundary values are not derived from `ptr->member` predicates, so branch-driving values are missed | **High** — the primary false-negative source here | After WI-08 (needs the value tree) |
| **WI-33 — Guard-aware null strategy** | NULL tests are emitted for pointers with no NULL guard, producing UB tests labelled as null-handling | **High** — correctness, not coverage | Independent, can start now |
| **WI-34 — Object-graph inputs for loop counts** | Loop 0/1/many needs constructed lists; overlaps FB2 | Medium | After WI-12 |

**Do not fix these now.** Recorded per Phase 0 rules.

### Overall Rating

**Analysis correctness: GOOD.** Branches, loops and drivability are identified correctly and
reported honestly. No incorrect claims were made.

**Test completeness: POOR for this function.** 3 of 10 human-expected scenarios are addressable;
the 2 tests that *are* generated target undefined behaviour rather than specified behaviour.

**Verdict:** the engine is **not producing incorrect analysis** — it is producing **incomplete
input generation**, concentrated in one identified root cause. That is a materially different and
far better position than an unsound algorithm, and it does not invalidate the Test Case Platform
roadmap. It sharpens the case for WI-08.

---

## VAL-02 — `xStreamBufferSetTriggerLevel`

**File:** `FreeRTOS-Kernel-main/stream_buffer.c:729` (located by
`grep -rn "^BaseType_t xStreamBufferSetTriggerLevel"`)
**Signature:** `BaseType_t xStreamBufferSetTriggerLevel( StreamBufferHandle_t xStreamBuffer, size_t xTriggerLevel )`
**Status:** `AWAITING HUMAN REVIEW`

**Why this target:** deliberately chosen to differ from VAL-01. It has a **scalar** parameter with
a real range check and a **genuine defensive guard** — so it acts as a *positive control* for the
boundary strategy and a direct probe of the WI-33 guard hypothesis.

### Manual Analysis (performed before running the generator)

**Purpose:** set the trigger level, rejecting values at or beyond the buffer length.

**Inputs**
| Parameter | Type | Notes |
|---|---|---|
| `xStreamBuffer` | `StreamBufferHandle_t` (pointer) | copied to a local at `:732`, guarded at `:737` |
| `xTriggerLevel` | `size_t` | **scalar**, drives both real branches |

**Output:** `pdPASS` (`:750`) or `pdFALSE` (`:754`).
**Post-state:** `pxStreamBuffer->xTriggerLevelBytes = xTriggerLevel` (`:749`) — only on the pass path.

**Control flow**
1. `:732` — `StreamBuffer_t * const pxStreamBuffer = xStreamBuffer;` — **parameter copied to a local**
2. `:737` — `configASSERT( pxStreamBuffer )` — **a real guard**, unlike VAL-01. In this
   configuration it expands to `if((x)==0){ taskDISABLE_INTERRUPTS(); for(;;); }` — it **halts**,
   it does not return an error
3. `:740` — `if( xTriggerLevel == 0 )` → coerced to 1 (`:742`)
4. `:747` — `if( xTriggerLevel < pxStreamBuffer->xLength )` → pass / fail

**Boundaries (human-derived)**
- `xTriggerLevel == 0` → coerced to 1 (`:740`)
- `xTriggerLevel == 1` → minimum valid
- `xTriggerLevel == xLength - 1` → last passing value
- `xTriggerLevel == xLength` → **first failing value** (`:747` is `<`, not `<=`)
- `xTriggerLevel == SIZE_MAX` → maximum
- `xStreamBuffer == NULL` → assert halt

**Human-expected set (8):** the six boundaries above, plus return-value assertions on both paths,
plus verification that `xTriggerLevelBytes` is written only on the pass path.

### Generator Output

`branches=3 loops=1`, 2 arguments, **7 requirements**.

```
xStreamBuffer   StreamBufferHandle_t  [pointer]  try: NULL, valid pointer
xTriggerLevel   size_t                [scalar]   try: 0, nominal, min, max
```

| Requirement | Category | Drivable |
|---|---|---|
| null/valid for `xStreamBuffer` | null-handling | **yes** |
| nominal + range extremes for `xTriggerLevel` | equivalence-class | **yes** |
| boundary around `expr == 0` | boundary | **NOT drivable** |
| for-loop iteration counts | loop | NOT drivable |
| if condition (both outcomes) ×2 | branch | NOT drivable |

Oracle: `stub-driven — output depends on 1 external call(s)`.

### Correct Results — the positive control

**The scalar boundary strategy works.** It derived `try: 0, nominal, min, max` for `xTriggerLevel`
and emitted a boundary requirement for `expr == 0` with an accurate rationale
(*"relational/equality comparison against a constant — test on and either side of the threshold"*).

**This is the decisive evidence for VAL-01's root cause.** The same strategy that was blind to
`pxNewListItem->xItemValue == portMAX_DELAY` correctly finds `xTriggerLevel == 0`. The difference
is not the comparison, the constant, or the branch — it is **scalar parameter vs. struct member
through a pointer**. VAL-01's diagnosis is confirmed by a working control, not merely inferred.

**Branch counting is also correct**, and more subtly than it first appears: `branches=3` = the two
source-level `if`s **plus** the `if` inside the expanded `configASSERT`, and `loops=1` is that
assert's `for(;;)`. The engine is analysing the genuinely-compiled code, not the pretty source.

### Missing Results

| Missing | Evidence |
|---|---|
| `xTriggerLevel == xLength` — the **first failing value** | `:747` uses `<`; this is the true pass/fail boundary and no requirement targets it |
| `xLength - 1` — last passing value | same |
| Return-value assertions (`pdPASS`/`pdFALSE`) | no expected values at generation (`OracleKind::None`) |
| `xTriggerLevelBytes` written only on pass | post-state not modelled |

### Unexpected Results

**1. The `expr == 0` boundary is reported NOT drivable — despite targeting a scalar parameter.**
Root cause: the boundary detected is the one inside `configASSERT( pxStreamBuffer )`, which tests
the **local copy** created at `:732`, not the parameter `xStreamBuffer`. The engine cannot connect
the local back to the parameter, so it correctly concludes it cannot drive it.
**This is a new root cause not seen in VAL-01.**

**2. A loop requirement was generated for an infinite error loop.** The `for(;;)` at the heart of
`configASSERT` produced *"cover 0, 1, and many iterations"* — meaningless for a halt-on-failure
construct. The engine cannot distinguish defensive-halt scaffolding from functional logic.

**3. Oracle reports "depends on 1 external call"** for a function whose only external interaction
is a trace macro and the assert. Worth confirming which symbol drove this classification.

### Root Cause Analysis

| Deficiency | Root cause | Category |
|---|---|---|
| `xTriggerLevel < pxStreamBuffer->xLength` boundary missed | comparison against a **struct member**, invisible to value strategies | **No member access analysis** — same as VAL-01 |
| `expr == 0` boundary not drivable | guard tests a **local copy** of the parameter (`:732`) | **Missing copy/alias propagation** — NEW |
| Loop requirement on `for(;;)` | assert scaffolding analysed as functional logic | **Missing guard/assert recognition** — NEW |
| No return-value or post-state assertions | expected values only exist after baseline recording | Intentional limitation (by design) |

### Roadmap Impact

**Strengthens existing items:**
- **WI-32 (Member-aware boundary strategy)** — now backed by a positive control. Two functions,
  two modules, one root cause, and a demonstration that the strategy is *sound* where the value is
  reachable. **Priority raised**: this is the single highest-value generation fix.
- **WI-08 (Parameter Tree)** — reinforced from a second direction; member reachability is the
  blocker for WI-32.

**Refines WI-33 (Guard-aware null strategy):** VAL-01 showed a pointer with **no** guard;
VAL-02 shows one **with** a guard that **halts rather than returns**. So the strategy needs three
outcomes, not two: *no guard* (UB — do not generate), *returning guard* (valuable — generate),
*halting guard* (generates a timeout, not a verdict — generate only if the runner reports it as a
distinct outcome). **This is a design change to WI-33, discovered by evidence.**

**New work items:**

| WI | Problem | Root cause | Complexity | Priority |
|---|---|---|---|---|
| **WI-35 — Copy/alias propagation** | Guards and predicates on a local copy of a parameter are not traced back to it, so drivable conditions are reported non-drivable. The `T * const local = param;` idiom is pervasive in FreeRTOS (`:732`, and identically in every stream-buffer function). | Missing copy/alias propagation | M | **High** — likely affects most FreeRTOS functions, cheap relative to WI-08 |
| **WI-36 — Assert/guard construct recognition** | `configASSERT` scaffolding is analysed as functional control flow, producing a meaningless loop requirement and inflating branch counts. | Missing guard detection | S–M | Medium — affects requirement quality and coverage denominators |

### Reviewer Notes

Please verify independently:
1. That `:740` and `:747` are the only *source-level* branches, and that `branches=3` is therefore
   correct once `configASSERT` is expanded.
2. That the `expr == 0` boundary does originate from `configASSERT(pxStreamBuffer)` and not from
   `if( xTriggerLevel == 0 )`. **My whole WI-35 case rests on this**; if it is the latter, the
   root cause is a genuine bug rather than missing alias propagation.
3. Whether 8 is a fair human-expected count.
4. The three-way guard classification proposed for WI-33.

### Overall Verdict

**Analysis correctness: GOOD.** Branch counting is correct including macro expansion; drivability
is reported honestly; the scalar boundary strategy demonstrably works.

**Test completeness: MODERATE** — better than VAL-01 because one parameter is a scalar the engine
can reach. The true pass/fail boundary (`< xLength`) is still missed, for the same member-access
reason.

**Most valuable outcome:** VAL-02 is a **positive control** that converts VAL-01's root-cause
diagnosis from inference into demonstrated fact, and it surfaced two new root causes (copy/alias
propagation, guard recognition) that no amount of speculation had predicted.

---

## VAL-02 Addendum — reviewer question 2 answered, and a second defect found

**Trigger:** reviewer note 2 asked whether `expr == 0` originates from `configASSERT(pxStreamBuffer)`
or from `if( xTriggerLevel == 0 )`, noting the WI-35 case rested on the answer.

**It was neither — it was both, and the question exposed a defect the report had missed.**
`expr == 0` is the assert on the local copy (WI-35 stands). But the report had silently accepted a
plan in which `if( xTriggerLevel == ( size_t ) 0 )` produced **no requirement at all**. That absence
was attributed to member access. It was not.

### Controlled experiment (four probes, one variable each)

| Probe | Source | Result | Conclusion |
|---|---|---|---|
| A | `if (n == 0)` direct scalar | `'n == 0'`, target `n` | drivable — baseline works |
| B | `int *q = p; if (q == 0)` | `'expr == 0'`, no target | **WI-35 confirmed** — reproduces the assert case |
| C | `if (n == 0)` | boundary requirement generated | boundary strategy sound |
| D | `if (n == (unsigned long) 0)` | **no boundary requirement at all** | **WI-37 — new defect** |

C and D differ by a cast and nothing else.

### WI-37 — cast-wrapped constants defeat boundary extraction  ·  **FIXED**

**Root cause (observed fact).** `StrategyEngine::extract_int_const`
([strategy_engine.cpp:208](../../../../native/Strategy/src/strategy_engine.cpp#L208)) handled
`IntLit`, `Paren`, `Unary` and `Ident`, and let every other node — including `ExprKind::Cast` —
fall through to `default: return false`. A failed constant extraction discards the whole
comparison, so the branch produced no boundary requirement and **no diagnostic**: a silent
false negative, invisible to every existing test.

**Why it mattered disproportionately.** Explicitly-cast constants are idiomatic in
MISRA-influenced embedded C. FreeRTOS writes `( size_t ) 0`, `( TickType_t ) 0`,
`( BaseType_t ) pdFALSE` throughout, so one missing switch case suppressed boundary generation
across the corpus while the suite stayed green.

**Code change.** One case, alongside `Paren`: `case ExprKind::Cast: return extract_int_const(e->a, out);`
The cast's *type* is deliberately ignored — narrowing is a separate question, and answering it
wrongly would be worse than not answering it.

**Regression test.** `WI-37: a cast around the constant does not suppress the boundary`
(`NativeTests/src/test_m8_strategy.cpp`). It asserts the boundary exists **and** that
`target == "n"`, since a boundary naming no target cannot become a test. **Falsified before
trusting it:** with the fix reverted the test fails `b != nullptr`; restored, it passes.

**Validation — measured, not assumed.**

| Check | Before | After |
|---|---|---|
| Probe D | no boundary requirement | `[boundary] 'n == 0'`, target `n` |
| `xStreamBufferSetTriggerLevel` | 6 requirements, no `xTriggerLevel` boundary | 7 requirements, incl. `[boundary] 'xTriggerLevel == 0'`, target `xTriggerLevel` |
| Generated tests for that function | — | 9 generated, **9/9 pass** |
| Native suite | 4378 / 0 | **4381 / 0** (exit 0) |

`expr == 0` correctly **remains** non-drivable after the fix — the change touched WI-37 and
nothing else. WI-35 is unaffected and still open.

### Corrections to VAL-02 as written above

1. **"Missing Results" mis-attributed.** The absent `xTriggerLevel == 0` boundary was blamed on
   member access. It was WI-37 (the cast). The genuine member-access gap in this function is only
   `xTriggerLevel < pxStreamBuffer->xLength` — WI-32 is narrower here than claimed.
2. **Requirement count.** The plan now yields **7**, not 6.
3. **WI-35 stands**, on probe B rather than on inference from `expr == 0` alone.

### Method note

The report reached a *correct* conclusion (WI-32 matters) via a *wrong* inference, and only a
reviewer's demand for independent verification exposed it. A missing requirement had been
explained rather than reproduced. Probes A–D cost minutes and converted the explanation into a
controlled result — cheaper than the redesign the wrong attribution would have justified.

**Branch counting** will be recorded as functional vs. defensive/assert-generated separately from
VAL-03 onward, per the approved guard model.

---

## CORRECTION to VAL-01 and VAL-02 — the shared root cause was misdiagnosed

Established by the ground-truth comparison
([groundtruth/GT-specimens.md](groundtruth/GT-specimens.md) §T2-A/B).

**Both reports blamed missing member-access analysis (WI-32). That capability exists.**
`prvCopyDataToQueue` yields `[boundary] 'pxQueue->uxItemSize == 0'` with
`target: pxQueue->uxItemSize` — a member path, derived and drivable.

What was actually happening:

| Report | Observed | Attributed to | Real cause |
|---|---|---|---|
| VAL-01 | no requirement for `pxNewListItem->xItemValue == portMAX_DELAY` | WI-32 | **WI-37** — `portMAX_DELAY` is `( TickType_t ) 0xffffffffUL`, a cast-wrapped constant. **Fixed**; the requirement now appears with values `{4294967294, 4294967295, 4294967296}` |
| VAL-01 | not drivable | WI-32 | **WI-35** — `list.c:143` copies the member into `xValueOfInsertion`; `:161` tests the copy |
| VAL-02 | `xTriggerLevel < pxStreamBuffer->xLength` missed | WI-32 | **WI-35** — `stream_buffer.c:732` copies the handle into a local |

**Consequences:** WI-32 is closed as a phantom. WI-35 is the single highest-value generation fix and
always was. VAL-01's "positive control" reasoning — that VAL-02 confirmed VAL-01's diagnosis — was
sound logic applied to a wrong hypothesis: both functions failed for the same reason, just not the
reason claimed.

**Method failure, stated plainly:** in both reports a *missing* requirement was **explained rather
than reproduced**. An explanation that fits the evidence is not a root cause. The controlled probes
that settled it took minutes; the wrong attribution stood for two full validation cycles and
misdirected the roadmap's top priority.

---

## STOP — awaiting human review

Per Phase 0 rules, no further validation target will be analysed until this report is manually
reviewed and approved.

**Please verify independently:**
1. `list.c:161` and `:192` are the only two branches.
2. `pxNewListItem->xItemValue` (`:143`) is genuinely the control-flow driver.
3. The judgement that NULL tests on unguarded pointers are of negative value.
4. That 10 is a fair human-expected test count — if you would expect a different set, the
   false-negative figures change accordingly.
