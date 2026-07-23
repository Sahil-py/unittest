# VAL-03 — results: `xQueueGenericReset` (queue.c:303)

Compared against [VAL-03-manual-analysis.md](VAL-03-manual-analysis.md), which was **written and
frozen before the engine was run**. Corrections to the manual analysis are recorded here, never
back-edited into it.

**Status:** `AWAITING HUMAN REVIEW`.

---

## 1. Prediction scorecard — 7 of 8 confirmed

| # | Prediction | Result |
|---|---|---|
| P1 | The `pdFAIL` return is unreachable with asserts enabled | **Confirmed by inspection**, not yet by execution (see §4) |
| P2 | 4 authored + 2 defensive branches | **CORRECT** — `branches=4`, `defensive: branches=2` |
| P3 | `bool = 2` (two `&&`) | **CORRECT** |
| P4 | 0 authored loops, 2 defensive | **CORRECT** — `loops=0`, `defensive: loops=2` |
| P5 | `uxLength` boundary is drivable | **CORRECT** — `[boundary] 'xQueue->uxLength >= 1'`, target `xQueue->uxLength`, values `{0,1,2}` |
| P6 | The `SIZE_MAX / uxLength` threshold is missed | **CORRECT** — no requirement targets it (WI-43) |
| P7 | Globals in/out = 0 | **CORRECT** |
| P8 | Oracle = stub-driven | **CORRECT** |

Coverage denominators corroborate independently: `decisions=6` = 4 authored + 2 defensive;
`branches=12` = 6 × 2; `conditions=3` = the three operands of the `&&` chain.

**The guard taxonomy behaved exactly as WI-36 intended.** Both `configASSERT`s were recognised
structurally as halting guards and excluded from the authored counts, while the returning guard
(the validation `if`) was counted as authored logic. This is the first specimen containing both
kinds, and the engine separated them without any macro name being hardcoded.

## 2. Where the manual analysis was WRONG

**Externals: I said 4, the engine found 5. The engine is right.**

I claimed `queueYIELD_IF_USING_PREEMPTION()` expands to nothing. It does not: with
`configUSE_PREEMPTION = 1` and one core it becomes `portYIELD_WITHIN_API()` → `portYIELD()` →
**`vPortGenerateSimulatedInterrupt( portINTERRUPT_YIELD )`** — a real call needing a real stub.

This is the **third** time across GT-timers, VAL-02 and now VAL-03 that I have mis-read a macro and
the engine has read the preprocessed reality correctly. The pattern is consistent enough to state as
a rule: *when a manual count and the engine disagree about a CALL, assume the macro expanded to
something before assuming the engine is wrong.*

## 3. CORRECTION — the tests DO build; I mis-diagnosed my own defect

**Retracted:** the claim that 16 tests were generated and none could run.

Re-measured after the fact, twice, deterministically:

| Command | Result |
|---|---|
| `gentests ... xQueueGenericReset` | **16/16 passed** |
| `gentests ... xQueueGenericReset --coverage` | build-failure |

**The harness links and runs.** Only the `--coverage` path fails — and my original VAL-03 run used
`--coverage`. So the defect was in the **coverage instrumentation I had added hours earlier**, and I
attributed it to the stub system.

**Two method errors, both mine:**

1. I confirmed a "link failure" by linking the harness manually with `cl`, **outside the engine's
   own build path**, which has bounded link-time recovery. My reproduction bypassed the very
   mechanism that makes it work.
2. I did not re-run the failing command **without** the flag I had just introduced. One control run
   would have isolated it immediately.

**Root cause (the real one).** `Instrumentor::walk` spliced probes at `span.byte_start` with **no
check that the span belongs to the file being instrumented**. Statements reached through a macro
carry spans into the header the macro was *defined* in; their offsets are meaningless in the CUT and
landed wherever the byte count reached:

```
int8_t * pcHead;  cdi_cov_mark(18);  /**< ... storage arcdi_cov_mark(40); ea. */
```

Fixed by refusing to probe a statement whose `span.file` is not the target file — correct rather
than merely safe, since code that is not in this file cannot be instrumented in it.

**And it corrected numbers I had already reported.** `prvInsertTimerInActiveList` was reported at
statement **64% (7/11)**; the true figure is **88% (7/8)**. The old denominator counted phantom
probes from foreign spans, so every coverage percentage produced before this fix was measured
against an inflated denominator. queue.c now reports 16/16 with statement 95%, decision 50%,
branch 75%.

**What survives from the original finding:** WI-44 itself — an external that cannot be stubbed was
identified, instrumented for, and never reported — is real, and the fix (naming it) stands. Its
*severity* was overstated: the harness links anyway because the backend recovers.

## 3-original. THE FINDING as first written (retained, and wrong)

```
GENERATED 16 test case(s)
DID NOT RUN: [build-failure] cl.exe compilation failed
```

Investigated rather than accepted:

| Step | Result |
|---|---|
| Compile the harness standalone (`cl /c`) | **succeeds, exit 0** |
| Compile **and link** | **fails**: `LNK2019: unresolved external symbol vPortGenerateSimulatedInterrupt referenced in function xQueueGenericSend` |
| Does the engine know it needs that stub? | **Yes** — it is one of the 5 in `STUBS NEEDED` |
| Does the harness emit call-counting for it? | **Yes** — `cdi_call_count("vPortGenerateSimulatedInterrupt")` in every test |
| Does the harness DEFINE it? | **No** — 4 of the 5 stubs are defined; this one is not |

So the engine identifies the dependency, instruments for it, and never provides it. The failure is at
**link**, not at generation — generation reports success.

**Severity: high.** Sixteen tests were generated for a real function in a real corpus and **none of
them can run**. Every quality question downstream — coverage, oracles, boundaries — is moot for this
function until the harness links.

### Root cause — FOUND, after measuring rather than inferring

The first three hypotheses were all wrong, and each was discarded by evidence:

| Hypothesis | Disproved by |
|---|---|
| Origin filter drops port headers as "toolchain" | Instrumented `classify_externals`: both `vPortEnterCritical` and `vPortGenerateSimulatedInterrupt` are **kept**, origin `Unknown` |
| Absent from `model.externals` | Same instrumentation — it **is** present |
| `HarnessGenerator::generate` skips it | `generate_tests` **never calls** `hg.generate()`; stubs come from the M10 renderer |

The instrumentation showed the one difference that matters: **`sym=0`** — the call does not resolve
to a symbol, so no signature is available.

`TestProjectBuilder` then does this, and its comment states the reasoning:

```cpp
// Without a known prototype we cannot emit a correct stub, so we emit none and let the real
// declaration/definition already present in the TU stand.
if (!(ext.sym && ext.sym->type && ext.sym->type->kind == TypeKind::Function)) continue;
```

That reasoning is **correct for the case it was written for** — a compiler intrinsic that the
preprocessed TU really does define, where a guessed `int(void)` stub would conflict with the real
definition. It is **wrong** for `vPortGenerateSimulatedInterrupt`, which is only *declared* in
`portmacro.h` and defined in a port `.c` that is not part of the harness. Nothing defines it, so the
link fails.

**The engine cannot distinguish the two cases from a missing signature alone** — and that is the
real defect: it silently assumed the benign one.

### FIX APPLIED — report it, do not guess a stub

Emitting a fallback stub would trade a link error for a type conflict, so the fix is not to guess.
It is to stop being silent: un-stubbable externals are now **collected and reported by name**
(`TestProject::unstubbable_externals`, surfaced through `cdi_project_get_unstubbable*`, ABI
**minor 20**).

```
GENERATED 16 test case(s)
  WARNING: 1 external(s) could not be stubbed (signature unknown).
           If they are not defined in the translation unit, the harness
           will NOT LINK:
             vPortGenerateSimulatedInterrupt
```

The harness still does not link — **that is honest**. The defect fixed here is the *silence*: an
opaque `cl.exe compilation failed` is now a named, actionable limitation delivered before the build
is even attempted. Making the harness link for this function additionally requires resolving why the
call has no symbol, which is the `unresolved_calls` thread from D-04 and is left open.

Regression test: `M18: an external that cannot be stubbed is reported, not silently skipped`.

### Original assessment, retained for the record

Established by measurement:

- The harness embeds the **whole translation unit**, so it needs stubs for every external referenced
  by **any** function in `queue.c` — not only by the CUT. The emitted stub list confirms this: it
  contains `xTaskGetSchedulerState`, `vTaskSuspendAll` and others that `xQueueGenericReset` never
  calls.
- The missing symbol is referenced from **`xQueueGenericSend`**, a non-CUT function in that same unit.
- `vPortGenerateSimulatedInterrupt` is **absent from the dependency list entirely** — `analyze`
  reports **zero** `vPort*` entries among 22 dependencies, while every `xTask*` from `task.h` is
  present with a full signature.
- Yet `vPortEnterCritical` and `vPortExitCritical` **are** emitted as stubs. So port-header functions
  are not uniformly dropped, and the two stub sources disagree.
- The declaration at `portmacro.h:192` is at top level and visible, so **absent declaration is ruled
  out** as the explanation.

**What is not yet known:** which selection rule admits `vPortEnterCritical` but not
`vPortGenerateSimulatedInterrupt`. Two components clearly disagree about what constitutes a
stubbable external, and the disagreement is silent until link time — but naming the exact rule
requires reading the stub-emission path, which is a focused follow-up rather than something to infer
from the outside. **Recorded as unknown rather than guessed**; the last three root causes in this
project were wrong precisely because a missing thing was explained instead of reproduced.

## 3b. WI-44b — why the call has no symbol: FOUND and REPRODUCED

Chased the remaining thread. `vPortGenerateSimulatedInterrupt` is declared perfectly normally at
`portmacro.h:192`, outside every `#if`. It is lost to **parser recovery**.

At `portmacro.h:175`, inside `#ifndef __GNUC__`, sits an MSVC extension at **file scope**:

```c
__pragma( warning( disable:4211 ) )
```

The parser cannot parse it, `sync_to_declaration()` recovers by skipping to the next `;` at brace
depth 0 — and the next `;` is the end of the declaration on line 192. **The recovery eats the
declaration.**

**Reproduced in 14 lines**, independent of the corpus:

```c
void before_pragma( int a );
__pragma( warning( disable:4211 ) )
void after_pragma( unsigned int n );      /* swallowed */
int cut( int x ){ before_pragma(x); after_pragma(1u); return x; }
```

| Symbol | Result |
|---|---|
| `before_pragma` (before the pragma) | resolved · EXTERNAL edge · **stubbable** |
| `after_pragma` (after it) | `unresolved_calls=1` · no signature · **un-stubbable** |

This is the complete causal chain for VAL-03's build failure:
**unparsed `__pragma` → recovery discards the next declaration → calls to it are unresolved →
no signature → no stub → harness does not link.**

### Fixed here: the symptom is no longer mute

`analyze` now connects the two facts it already had:

```
STUBS (external functions) = 2   signature_known=1  unknown=1

  NOTE: 1 external(s) have no known signature, and this analysis raised
        1 parse error(s) and 0 warning(s). A construct that fails to parse
        makes recovery skip to the next ';', which discards the declaration
        that follows it - so these are very likely the same defect.
```

Reported together because separately they read as two unrelated facts and nothing told a user the
second explains the first.

### NOT fixed — and it needs a decision, not a guess

Two candidate fixes, neither of which is mine to take unilaterally:

| Option | Why it is blocked |
|---|---|
| **A. Make recovery not swallow the following declaration** | A change to `sync_to_declaration` — parser LOGIC. The unfreeze was scoped to the span fix, with "do not perform unrelated parser refactoring". This is unrelated. |
| **B. Teach the profile about `__pragma`** | The designed door for compiler-specific syntax (ADR-001) — but the analysis profile is **`tasking/tc1.8`**, and `__pragma` is MSVC. Teaching MSVC syntax to the TASKING profile is simply wrong; it needs per-target profile selection, which is the parked **P2** milestone. |

**My recommendation: A.** It is compiler-independent and fixes a whole class — *any* unparsed
construct currently discards the declaration after it, silently, for every compiler and every
extension we do not yet model. B only fixes `__pragma`, and only once P2 exists. A is also small:
recovery should stop at a construct boundary rather than consuming the next one.

**Scope note:** A is a second parser change. The first was approved as a specific correctness fix,
and I am not treating that approval as open-ended.

## 4. P1 — the returning guard is unreachable, and could not be executed to prove it

The prediction stands on inspection: `xReturn = pdFAIL` is set in the `else`, and three lines later
`configASSERT( xReturn != pdFAIL )` halts on exactly that value. In any assert-enabled build the
"returning" guard never returns.

**It could not be confirmed by execution, because the harness does not link.** Stated as
inspection-only rather than claimed as measured.

**Consequence for WI-33, if it holds:** the three-category model (no guard / returning guard /
halting guard) classifies guards as though the category were a property of the source. It is not —
here it is a property of the **configuration**. A static classifier would label this guard
"returning" and be wrong for every debug build. WI-33 needs a fourth state, or the category must be
computed per-configuration rather than per-guard.

## 5. Requirement quality

**15 requirements, against a human-expected 9.** Two observations rather than a verdict:

- **A duplicate.** `[null-handling] null check on 'xQueue'` appears **twice** — once from
  `configASSERT( pxQueue )` and once from the `pxQueue != NULL` operand of the validation `if`. Both
  resolve through the alias to `xQueue` and produce the identical test. Worse, the second is
  **unreachable**: the assert halts on NULL before the validation is evaluated. One wasted test, and
  one test asserting a path that cannot be taken.
- **The overflow check is untested.** `( SIZE_MAX / uxLength ) >= uxItemSize` guards a genuine
  division-by-zero and a real overflow, and no requirement targets it. This is WI-43 — the threshold
  is a computed expression over two member reads, not a constant.

## 6. Roadmap impact

| Item | Change |
|---|---|
| **WI-36** | Confirmed working on the hardest available specimen: two halting guards and one returning guard in one body, separated correctly |
| **WI-35 / WI-32** | Confirmed again — `xQueue->uxLength` is drivable through a `const` alias |
| **WI-43** | Confirmed a second time, on a different and more dangerous predicate (div-by-zero / overflow) |
| **WI-33** | **Design change needed.** Guard category is configuration-dependent, not a source property |
| **WI-44 (new)** | **Generated harness fails to link: a required stub is identified but not emitted.** High severity — 16 tests, none runnable |
| **WI-45 (new)** | Duplicate and unreachable null requirements when an assert and an explicit NULL test guard the same pointer |

---

## STOP — awaiting human review

Per Phase 0 rules, no further validation target will be analysed until this is reviewed.

**Please verify independently:**
1. That `queueYIELD_IF_USING_PREEMPTION` really does expand to `vPortGenerateSimulatedInterrupt` in
   this configuration — my manual analysis was wrong here and I would rather it be double-checked.
2. That `configASSERT( xReturn != pdFAIL )` makes the `pdFAIL` return unreachable, since WI-33's
   redesign rests on it.
3. Whether 9 is a fair human-expected count for this function.
4. Whether WI-44 should preempt the remaining generation-quality work — my view is yes: tests that
   cannot run make every other quality metric unmeasurable.
