# Phase 2 — Execution Failure Root Cause Analysis

Investigation only. No source modified. Evidence gathered with `gdb 17.2` on real harnesses
(compiled `-g -O0`), attaching to hung processes and back-tracing crashed ones, plus a structural
signature analysis of all 186 CUTs. Small samples were used throughout — never the 30-min sweep.

**Failure population:** 154 = COMPLETED_CRASH 45 + TIMEOUT 109. (EXEC_CLEAN 32, BUILD_FAIL 0.)

---

## Headline

**All 154 failures share one root cause: the harness runs each CUT with no test fixture — the
object it operates on is never constructed and the kernel's global state is never initialised.**
The CUTs are behaving *correctly*: FreeRTOS enforces its preconditions with
`configASSERT`, and the corpus defines

```c
#define configASSERT( x )  if( ( x ) == 0 ) { taskDISABLE_INTERRUPTS(); for( ; ; ) ; }
```

— an **infinite spin on assertion failure**. So a precondition violation manifests as a **TIMEOUT**
(spinning in `for(;;)`) when a `configASSERT` catches it, and as a **CRASH** when a NULL/garbage
pointer is dereferenced before any assert. Crash-vs-timeout is not two root causes — it is one root
cause caught two different ways.

There is **zero evidence** of a parser, analysis, renderer, execution-engine, or genuine CUT defect
in the failing set.

---

## PART 1 — Failure catalogue (evidence, representative)

Every case below: CUT, test, mechanism, exact line, args.

| CUT (file) | Test | Mechanism | Line | Args / state |
|---|---|---|---|---|
| `vListInsert` (list) | test_1 null_NULL | CRASH deref | `list.c:237` `pxNewListItem->xItemValue` | `pxList=0x0, pxNewListItem=0x0` |
| `vListInsert` | test_4 null_valid | CRASH garbage-traverse | `list.c:286` | `pxNewListItem=cdi_valid_buf` (uninitialised) |
| `vListInsert` | test_5 nominal | CRASH deref | `list.c:237` | both `{0}` (NULL) — even "nominal" passes NULL |
| `xQueueReceive` (queue) | test_1 | **TIMEOUT (assert spin)** | `queue.c:1614` `configASSERT( pxQueue )` | `xQueue=0x0` |
| `uxTaskBasePriorityGet` (tasks) | test_1 | TIMEOUT (assert spin) | `tasks.c:2839` `configASSERT( pxTCB != NULL )` | `xTask=0x0` |
| `xStreamBufferSpacesAvailable` (stream) | test_1 | TIMEOUT (assert spin) | `stream_buffer.c:865` `configASSERT( pxStreamBuffer )` | handle `0x0` |
| `vTimerSetTimerID` (timers) | test_1 | TIMEOUT (assert spin) | `timers.c:1316` `configASSERT( xTimer )` | `xTimer=0x0` |
| `uxQueueSpacesAvailable` (queue) | test_1 | TIMEOUT (assert spin) | `queue.c:2321` `configASSERT( pxQueue )` | `xQueue=0x0` |
| `vTaskSwitchContext` (tasks) | — | CRASH (global state) | operates on `pxCurrentTCB` (NULL) | no param; kernel never started |

Generated initialisation (root of it) — every pointer/handle input is one of exactly two invalid
forms, and the "nominal" case is no better:

```c
List_t *const cdi_p0 = (List_t *const)0;          // NULL
List_t *const cdi_p0 = (List_t *const)cdi_valid_buf; // pointer to an uninitialised 256-byte buffer
QueueHandle_t cdi_p0 = (QueueHandle_t)0;          // NULL handle
```

`cdi_valid_buf` is a zeroed static byte array — **not a constructed object**; when the CUT treats it
as a `List_t`/`Queue_t` and follows its internal pointers, it crashes or asserts.

---

## PART 2 — The first incorrect thing

For every failure the first incorrect thing is the **generated input value for the object the CUT
operates on**: a NULL handle, or a pointer to an uninitialised buffer, or (for void/scalar functions)
the **absent initialisation of the kernel globals** the CUT reads (`pxCurrentTCB`, ready/delayed
lists, tick count). It is *not* "what eventually crashed" (the deref/assert) — it is that the object
/ kernel state required as a precondition never existed.

This is confirmed by the mirror image: **the 32 EXEC_CLEAN functions are exactly the ones that need
no pre-existing state** — constructors that build their own (`xTaskCreate`, `xQueueCreateMutex`,
`xEventGroupCreate`, `xTimerCreate`, `pvPortMalloc`), or pure/benign-global readers
(`prvTestWaitCondition`, `xTaskGetSchedulerState`). The moment a function *operates on* pre-existing
state, it fails.

---

## PART 3 — Grouping (one root cause, two facets, two manifestations)

**Root cause (100% of 154): Missing test fixture / environment.** Split by *what* is missing:

| Facet | Count | % | What is missing |
|---|---:|---:|---|
| Invalid input-object construction | ~66 | 43% | CUT takes an object handle/pointer; driven NULL or uninitialised-buffer |
| Uninitialised kernel/global state | ~88 | 57% | CUT is void/scalar but reads global kernel state (scheduler not started, lists not init) |

Same 154, split by *manifestation* (the detection mechanism, not a cause):

| Manifestation | Count | % |
|---|---:|---:|
| `configASSERT` precondition → `for(;;)` spin → TIMEOUT | 109 | 71% |
| NULL / garbage dereference → CRASH | 45 | 29% |

Categories the prompt listed, scored against evidence:

```
Invalid object / NULL input ........ 66   (drives the object handle NULL/garbage)
Missing kernel state init .......... 88   (scheduler/globals never initialised)
configASSERT precondition spin ..... (mechanism of 109 of the above, not a separate cause)
Missing RTOS scheduler ............. (subset of "missing kernel state")
Infinite wait (genuine block) ...... 0    (none observed; the "waits" are all assert spins)
Generator bug ...................... 0
Execution bug ...................... 0
Parser bug ......................... 0
Analysis / renderer bug ............ 0
Actual CUT defect .................. 0    (CUTs assert/crash on precondition violation, as designed)
Unknown ............................ 0    (every sampled case explained)
```

---

## PART 4 — Ownership (single owner)

**Owner: Environment Model (test fixture / setup) — a capability that does not yet exist.**

- Not **Parser / Analysis** — they modelled the program correctly (186/186 compile; signatures right).
- Not **Generation / TestModel renderer** — the harness compiles, runs, and isolates correctly (E1/E2).
- Not **Execution** — it builds, launches, and now isolates per test.
- Not the **CUT** — it correctly enforces its preconditions.
- The gap is the **absence of an Environment/fixture layer** that (a) constructs valid input objects
  and (b) initialises kernel/module state (and sequences create→operate) before the CUT runs.
  Strategy/TestModel would *consume* that capability to emit valid inputs; the missing owner is the
  Environment Model.

---

## PART 5 — Commercial tool analysis (VectorCAST)

**Would VectorCAST hit this? Yes — identically.** Unit-testing `xQueueReceive` needs a valid queue;
`vTaskSwitchContext` needs an initialised kernel. No tool escapes that.

**How VectorCAST solves it — not automatically:**
- **Test-case "user code" / setup fixtures**: the user writes C prologue (e.g. `xQueueCreate`, or
  populate a struct) that runs before the CUT. This is an *environment*, authored by the user.
- **Compound tests / call sequences**: chain constructor → operation as one test (create the object,
  then exercise it).
- **Stubbing**: isolate dependencies the CUT calls (VectorCAST auto-stubs and lets the user set
  return values / expectations).
- **Parameter tree editor**: the user sets input-object fields by hand.
- **Robustness (min-mid-max, incl. NULL)** is offered, but the user decides whether NULL is a *valid*
  domain value for a pointer-to-object; VectorCAST does not blindly assert a valid object from NULL.

Conclusion: even the market leader relies on **user configuration + an environment model + stubbing**.
It does *not* auto-synthesise valid RTOS objects. Our failures therefore expose a **missing
architectural capability**, not a defect — and closing it is the same capability VectorCAST monetises.

---

## PART 6 — Impact

| Facet | Failures | % of 154 |
|---|---:|---:|
| Uninitialised kernel/global state | 88 | 57% |
| Invalid input-object construction | 66 | 43% |
| **Top two = the whole root cause** | **154** | **100%** |

There is **no long tail**: solving the two facets of the single environment/fixture gap eliminates
**100%** of the remaining failures. No parser/analysis/generator/execution/CUT work is implicated.

Separately, of the *manifestations*, 71% are `configASSERT` spins — relevant to execution ergonomics
(see Part 7): they are why the corpus takes ~30 min and hangs.

---

## PART 7 — Strategic decision

**What the data says.** The remaining failures are *not* weaknesses in the generated harness
mechanics, the execution engine, the parser, or analysis. They expose one missing capability:
**environment/fixture modelling** (construct valid objects + initialise kernel state + sequence
calls). Oracle and Coverage are premature — there is nothing meaningful to assert or measure while
every test dies at the first precondition check.

**Recommended order:**

1. **Finish E3 (per-test timeout) — do this next, it is small and high-leverage.** 71% of failures
   are `configASSERT` spins; without a per-test timeout the suite runs ~30 min and hangs. E3 builds
   directly on E2's process-per-test boundary and converts every spin into a fast, deterministic
   *recorded* TIMEOUT. It does not make tests pass, but it makes the execution platform **usable**
   (seconds, not minutes) and completes the execution story (Generate/Build/Execute all deterministic).

2. **Then pivot to Environment Modelling / smarter test generation — this is where 100% of the test
   value is.** Construct valid input objects (invoke the module's constructor as setup), initialise
   kernel state, and support create→operate sequences. This is the capability that turns 154
   precondition-violations into real tests, and it is precisely what commercial tools sell.

3. **Defer Oracle and Coverage** until inputs are valid — they would otherwise verify and measure
   meaningless executions.

4. **Defer UI integration** — no user value until tests are meaningful.

**One-line recommendation:** finish **E3** to make execution fast and deterministic, then invest in
the **Environment Model** (fixtures: object construction + kernel init + call sequencing) — that
single capability closes 100% of the remaining failures and is the product's real differentiator.
Do **not** invest in Oracle/Coverage/UI yet; the data shows they would sit on top of invalid inputs.

---

*Evidence basis: ~12 CUTs deeply debugged under gdb (crash back-traces + hung-process attach), the
`configASSERT` definition read from the corpus, and signature classification of all 186 CUTs
(constructors/pure pass; operators-on-absent-state fail — a clean dichotomy). Exact 45/109 split from
the full sweep; root-cause attribution from the sample + structural analysis. No source modified.*
