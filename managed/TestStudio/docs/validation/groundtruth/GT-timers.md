# GT-01 — Manual ground truth: `timers.c`

**Subject:** `FreeRTOS-Kernel-main/timers.c` (1343 lines)
**Method:** derived **by reading the source**, line by line. The engine was **not** run to produce
anything in this document. That independence is the whole value — a ground truth generated from the
tool under test cannot falsify the tool under test.
**Compiler scope:** GCC only.
**Status:** `AWAITING HUMAN REVIEW` — nothing here has been compared against engine output yet.

**Why this file:** 39 functions, 9 static-storage objects, internal `prv*` helpers (a real call
graph), function pointers, a union, config-conditional compilation, and pointer-swapped `List_t`
globals. It exercises most of the taxonomy at a size where exhaustive manual analysis is honest.

---

## 0. Configuration — must be pinned before any count means anything

Every count below is **only** valid for this configuration. `timers.c` is wrapped entirely in
`#if ( configUSE_TIMERS == 1 )`; at 0 the file is empty.

| Macro | Value | Source | Effect on this file |
|---|---|---|---|
| `configUSE_TIMERS` | 1 | config | file is compiled at all |
| `configSUPPORT_STATIC_ALLOCATION` | 1 | config | `xTimerCreateStatic`, `xTimerGetStaticBuffer` exist; static queue path taken |
| `configSUPPORT_DYNAMIC_ALLOCATION` | 1 | config | `xTimerCreate` exists; `vPortFree` path in DELETE exists |
| `INCLUDE_xTimerPendFunctionCall` | 0 | config | **removes 2 functions**, the union's 2nd member, and a branch in `prvProcessReceivedCommands` |
| `configUSE_TRACE_FACILITY` | 0 | config | **removes 2 functions** and the `uxTimerNumber` member |
| `configQUEUE_REGISTRY_SIZE` | 0 | config | removes the `vQueueAddToRegistry` call — **must not appear as a call-graph edge** |
| `configNUMBER_OF_CORES` | **1 (defaulted)** | *commented out* in the template | removes all affinity branches |
| `configUSE_CORE_AFFINITY` | 0 | config | same |
| `configUSE_DAEMON_TASK_STARTUP_HOOK` | 0 | config | removes hook call in `prvTimerTask` |
| `configASSERT` | **defined** | config | each `configASSERT` = **1 branch + 1 infinite loop** |
| `configTIMER_QUEUE_LENGTH` | 10 | config | array size |

> **Caution recorded during analysis.** `configNUMBER_OF_CORES` first appeared to be the literal
> placeholder `[Num of available cores]`. It is inside a comment block (lines 512–514) and is
> therefore *undefined*, defaulting to 1. Reported here because a grep-based tool that ignores
> comments would conclude the config is malformed and produce garbage downstream.

**Macro expansions that change the shape of the code:**

| Macro | Expands to | Consequence |
|---|---|---|
| `configASSERT(x)` | `if((x)==0){ taskDISABLE_INTERRUPTS(); for(;;); }` | +1 branch, +1 infinite loop, **halts — never returns** |
| `mtCOVERAGE_TEST_MARKER()` | *nothing* | empty `else` blocks — real branches, zero behaviour |
| `traceTIMER_EXPIRED(x)`, `traceENTER_*`, `traceRETURN_*` | *nothing* | must **not** appear as call-graph edges |
| `configCONTROL_INFINITE_LOOP()` | *nothing* | `for( ; ; )` in `prvTimerTask` |
| `portTASK_FUNCTION(f, p)` | `void f( void * p )` | `prvTimerTask`'s signature is **macro-generated** |
| `listLIST_IS_EMPTY`, `listGET_OWNER_OF_HEAD_ENTRY`, … | pointer chases | **not calls** — must not be edges |

---

## 1. Function inventory — 28 compiled, 4 excluded

**Excluded by configuration (must NOT appear in engine output):**

| Function | Excluded by |
|---|---|
| `xTimerPendFunctionCall` | `INCLUDE_xTimerPendFunctionCall == 0` |
| `xTimerPendFunctionCallFromISR` | `INCLUDE_xTimerPendFunctionCall == 0` |
| `uxTimerGetTimerNumber` | `configUSE_TRACE_FACILITY == 0` |
| `vTimerSetTimerNumber` | `configUSE_TRACE_FACILITY == 0` |

**Compiled: 17 external + 11 internal (`static`) = 28.**

---

## 2. Static-storage objects — 9 total, and the split matters

| # | Name | Type | Scope | Init | Notes |
|---|---|---|---|---|---|
| 1 | `xActiveTimerList1` | `List_t` | file | none | |
| 2 | `xActiveTimerList2` | `List_t` | file | none | |
| 3 | `pxCurrentTimerList` | `List_t *` | file | none | **aliases** #1 or #2 |
| 4 | `pxOverflowTimerList` | `List_t *` | file | none | **aliases** the other of #1/#2 |
| 5 | `xTimerQueue` | `QueueHandle_t` | file | `NULL` | init guard for the whole module |
| 6 | `xTimerTaskHandle` | `TaskHandle_t` | file | `NULL` | |
| 7 | `xLastTime` | `TickType_t` | **block** (`prvSampleTimeNow`) | `0` | **carries state between calls** |
| 8 | `xStaticTimerQueue` | `StaticQueue_t` | **block** (`prvCheckForValidListAndQueue`) | none | |
| 9 | `ucStaticTimerQueueStorage` | `uint8_t[10 * sizeof(DaemonTaskMessage_t)]` | **block** (same) | none | |

**Cross-check:** `grep -c PRIVILEGED_DATA timers.c` = 9. Independent agreement with the hand count.

**Two checks that will separate a real implementation from a superficial one:**
- **B2:** an engine reporting **6** globals is scanning file scope only and missing #7–#9. They are
  still global state and still contaminate the next test.
- **G8/B4:** `xLastTime` (#7) makes `prvSampleTimeNow` **order-dependent**: the same inputs give a
  different result on the second call. Any test of it that does not reset `xLastTime` is unsound,
  and `vTimerResetState` does **not** reset it — it resets only #5 and #6.

---

## 3. Types

| Type | Kind | Notes |
|---|---|---|
| `Timer_t` (`xTIMER`) | struct, 6 members in this config | `pxCallbackFunction` is a **function pointer**; `xTimerListItem` is an **embedded struct**; `uxTimerNumber` **absent** (trace off) |
| `TimerParameter_t` | struct, 2 members | |
| `CallbackParameters_t` | struct, 3 members | **type exists but is never instantiated** in this config |
| `DaemonTaskMessage_t` | struct with a **union** | in this config the union `u` has **exactly one member** (`xTimerParameters`) — the discriminator `xMessageID` is then effectively unused for member selection |
| `TimerHandle_t` | opaque `struct tmrTimerControl *` | **the struct is private to this .c file** — a driver in another TU cannot construct one without including the definition |

## 4. Per-function ground truth

Legend — **F** = functional branches, **A** = assert-generated branches, **C** = conditions
(F plus extra `&&`/`||` operands), **L** = loops (∞ = infinite).
"Alias" = `Timer_t * pxTimer = xTimer;` — the **WI-35** pattern.

### External linkage (17)

| # | Function | Params (ptr) | F | A | C | L | Globals R | Globals W | Alias |
|---|---|---|---|---|---|---|---|---|---|
| 1 | `xTimerCreateTimerTask` | 0 | 2 | 1 | 2 | 1∞ | `xTimerQueue` | `xTimerTaskHandle` | – |
| 2 | `xTimerCreate` | 5 (3) | 1 | 0 | 1 | 0 | – | – | – |
| 3 | `xTimerCreateStatic` | 6 (4) | 1 | 2 | 1 | 2∞ | – | – | – |
| 4 | `xTimerGenericCommandFromTask` | 5 (2) | 3 | 1 | 4 | 1∞ | `xTimerQueue` | – | – |
| 5 | `xTimerGenericCommandFromISR` | 5 (2) | 2 | 1 | 3 | 1∞ | `xTimerQueue` | – | – |
| 6 | `xTimerGetTimerDaemonTaskHandle` | 0 | 0 | 1 | 0 | 1∞ | `xTimerTaskHandle` | – | – |
| 7 | `xTimerGetPeriod` | 1 (1) | 0 | 1 | 0 | 1∞ | – | – | ✔ |
| 8 | `vTimerSetReloadMode` | 2 (1) | 1 | 1 | 1 | 1∞ | – | – | ✔ |
| 9 | `xTimerGetReloadMode` | 1 (1) | 1 | 1 | 1 | 1∞ | – | – | ✔ |
| 10 | `uxTimerGetReloadMode` | 1 (1) | 0 | 0 | 0 | 0 | – | – | – |
| 11 | `xTimerGetExpiryTime` | 1 (1) | 0 | 1 | 0 | 1∞ | – | – | ✔ |
| 12 | `xTimerGetStaticBuffer` | 2 (2) | 1 | 1 | 1 | 1∞ | – | – | ✔ |
| 13 | `pcTimerGetName` | 1 (1) | 0 | 1 | 0 | 1∞ | – | – | ✔ |
| 14 | `xTimerIsTimerActive` | 1 (1) | 1 | 1 | 1 | 1∞ | – | – | ✔ |
| 15 | `pvTimerGetTimerID` | 1 (1) | 0 | 1 | 0 | 1∞ | – | – | ✔ |
| 16 | `vTimerSetTimerID` | 2 (2) | 0 | 1 | 0 | 1∞ | – | – | ✔ |
| 17 | `vTimerResetState` | 0 | 0 | 0 | 0 | 0 | – | `xTimerQueue`, `xTimerTaskHandle` | – |

### Internal linkage (11)

| # | Function | Params (ptr) | F | A | C | L | Globals R | Globals W | Alias |
|---|---|---|---|---|---|---|---|---|---|
| 18 | `prvInitialiseNewTimer` | 6 (4) | 1 | 1 | 1 | 1∞ | – | – | – |
| 19 | `prvReloadTimer` | 3 (1) | 1 | 0 | 1 | 1 | – | – | – |
| 20 | `prvProcessExpiredTimer` | 2 | 1 | 0 | 1 | 0 | `pxCurrentTimerList` | – | – |
| 21 | `prvTimerTask` | 1 (1) | 0 | 0 | 0 | 1∞ | – | – | – |
| 22 | `prvProcessTimerOrBlockTask` | 2 | 4 | 0 | 5 | 0 | `pxOverflowTimerList`, `xTimerQueue` | – | – |
| 23 | `prvGetNextExpireTime` | 1 (1) | 1 | 0 | 1 | 0 | `pxCurrentTimerList` | *via param* | – |
| 24 | `prvSampleTimeNow` | 1 (1) | 1 | 0 | 1 | 0 | `xLastTime` | `xLastTime`, *via param* | – |
| 25 | `prvInsertTimerInActiveList` | 4 (1) | 3 | 0 | 4 | 0 | `pxCurrentTimerList`, `pxOverflowTimerList` | *lists, via callee* | – |
| 26 | `prvProcessReceivedCommands` | 0 | 6 + switch | 1 | 6 | 2 (1∞) | `xTimerQueue` | – | – |
| 27 | `prvSwitchTimerLists` | 0 | 1 | 0 | 1 | 1 | `pxCurrentTimerList`, `pxOverflowTimerList` | **both (swap)** | – |
| 28 | `prvCheckForValidListAndQueue` | 0 | 1 | 0 | 1 | 0 | `xTimerQueue` | #1–#5, #8, #9 | – |

**Totals — the headline numbers to compare against:**

| Metric | Manual count |
|---|---|
| Functions compiled | **28** (17 external, 11 internal) |
| Functions excluded by config | **4** |
| Functional branches | **31** |
| Assert-generated branches | **16** |
| **Total branches** | **47** |
| Conditions (branches + extra `&&` operands) | **35 functional** |
| Loops | **19** (16 assert-`for(;;)`, 3 real: `prvReloadTimer`, `prvSwitchTimerLists`, `prvProcessReceivedCommands`) + `prvTimerTask`'s `for(;;)` |
| `switch` statements | **1** (9 case labels → **5** distinct outcomes + default) |
| Static-storage objects | **9** (6 file, 3 block) |

> **The single most useful check in this document:** 16 of 47 branches (34%) and 16 of ~20 loops are
> **generated by `configASSERT`**, not written by the author. An engine reporting "47 branches, 12%
> covered" is arithmetically right and practically useless. Functional vs defensive must be
> separated — this is **WI-36**, and this file quantifies why it matters.

### Notable per-function detail

**`prvProcessReceivedCommands` (26)** — the richest single function:
- `while( xQueueReceive(...) != pdFAIL )` — **loop count controlled entirely by a stub** (D9/H2)
- `switch( xMessage.xMessageID )` — 9 labels, 5 outcomes via fall-through grouping:
  `START|START_FROM_ISR|RESET|RESET_FROM_ISR` · `STOP|STOP_FROM_ISR` ·
  `CHANGE_PERIOD|CHANGE_PERIOD_FROM_ISR` · `DELETE` · `default`
  — a tool reporting "9 cases" is counting labels; the meaningful number is **5**
- The `xMessage.xMessageID < 0` block is **excluded** (`INCLUDE_xTimerPendFunctionCall == 0`), so
  `if( xMessage.xMessageID >= 0 )` is **always true** here — dead-but-compiled defensive code
- reaches `xMessage.u.xTimerParameters.pxTimer` — **nested member through a union** (C10/C11)
- contains an **indirect call** `pxTimer->pxCallbackFunction(...)`

**`prvInsertTimerInActiveList` (25)** — best boundary specimen: 3 branches / 4 conditions, all on
scalar params, with `xNextExpiryTime <= xTimeNow` and `(xTimeNow - xCommandTime) >= period`
(unsigned wrap is deliberate). Boundaries here are drivable **without** WI-32 or WI-35.

**`prvSwitchTimerLists` (27)** — cleanest global-oracle specimen: no params, no return, and its
entire observable effect is swapping `pxCurrentTimerList` / `pxOverflowTimerList` (G3).

**`xTimerGetStaticBuffer` (12)** — the only **double-pointer output param** (C5).

**`xTimerCreateStatic` (3)** — `pxNewTimer = (Timer_t *)pxTimerBuffer` immediately after
`configASSERT(pxTimerBuffer)`, then `if( pxNewTimer != NULL )`. Since the assert already halts on
NULL, **the false arm is unreachable in this config** — a defensive branch that can never be
covered. Any tool promising 100% branch coverage here is promising something impossible.

---

## 5. Call graph

### Internal edges (caller → callee, within the TU) — 13 direct

```
xTimerCreateTimerTask      → prvCheckForValidListAndQueue
xTimerCreate               → prvInitialiseNewTimer
xTimerCreateStatic         → prvInitialiseNewTimer
prvInitialiseNewTimer      → prvCheckForValidListAndQueue
uxTimerGetReloadMode       → xTimerGetReloadMode          [public → public]
prvTimerTask               → prvGetNextExpireTime
prvTimerTask               → prvProcessTimerOrBlockTask
prvTimerTask               → prvProcessReceivedCommands
prvProcessTimerOrBlockTask → prvSampleTimeNow
prvProcessTimerOrBlockTask → prvProcessExpiredTimer
prvSampleTimeNow           → prvSwitchTimerLists
prvSwitchTimerLists        → prvProcessExpiredTimer
prvProcessExpiredTimer     → prvReloadTimer
prvReloadTimer             → prvInsertTimerInActiveList
prvProcessReceivedCommands → prvSampleTimeNow
prvProcessReceivedCommands → prvInsertTimerInActiveList
prvProcessReceivedCommands → prvReloadTimer
```

### Indirect calls — 3 sites, one target type

All three are `pxTimer->pxCallbackFunction( (TimerHandle_t) pxTimer )`, type
`TimerCallbackFunction_t` = `void (*)( TimerHandle_t )`:

| Site | Function |
|---|---|
| `timers.c:709` | `prvReloadTimer` |
| `timers.c:740` | `prvProcessExpiredTimer` |
| `timers.c:1019` | `prvProcessReceivedCommands` |

(The 4th, `pxCallback->pxCallbackFunction(...)` at `:956`, is **config-excluded** and must not appear.)

### Address-taken functions — 1

`&prvTimerTask`, passed to `xTaskCreateStatic` (`:295`). **It is never called directly anywhere in
the file.**

> **The sharpest call-graph check available.** A direct-call-only graph will report `prvTimerTask`
> as unreachable dead code — and, transitively, `prvGetNextExpireTime`,
> `prvProcessTimerOrBlockTask`, and `prvProcessReceivedCommands` too, since `prvTimerTask` is their
> **only** caller. One missed address-taken edge mis-classifies **4 of 28 functions (14%)**. If the
> engine prunes "unreachable" functions from generation, those four get no tests and nothing
> reports an error.

### Structure

- **Roots (no internal caller): 17** — the 16 externally-linked functions except
  `xTimerGetReloadMode` (called by `uxTimerGetReloadMode`), plus `prvTimerTask` (reachable only via
  its address) and `prvCheckForValidListAndQueue`/`prvInitialiseNewTimer` are **not** roots.
- **Leaves (no internal outgoing call):** `prvGetNextExpireTime`, `prvCheckForValidListAndQueue`,
  `prvInsertTimerInActiveList`, `xTimerGetReloadMode`, and every simple accessor (7–16).
- **Cycles: none. The internal call graph is a DAG.** Verified by walking every path from each root.
- **Maximum internal depth: 5** —
  `prvTimerTask → prvProcessTimerOrBlockTask → prvSampleTimeNow → prvSwitchTimerLists →
  prvProcessExpiredTimer → prvReloadTimer → prvInsertTimerInActiveList` (6 edges).
- **Multiple callers:** `prvProcessExpiredTimer` (2), `prvSampleTimeNow` (2),
  `prvInsertTimerInActiveList` (2), `prvReloadTimer` (2), `prvInitialiseNewTimer` (2),
  `prvCheckForValidListAndQueue` (2).

### External calls needing stubs — 16 distinct

`pvPortMalloc` · `vPortFree` · `vListInitialise` · `vListInitialiseItem` · `vListInsert` ·
`uxListRemove` · `xQueueCreateStatic` · `xQueueSendToBack` · `xQueueSendToBackFromISR` ·
`xQueueReceive` · `vQueueWaitForMessageRestricted` · `xTaskCreateStatic` · `xTaskGetTickCount` ·
`xTaskGetSchedulerState` · `vTaskSuspendAll` · `xTaskResumeAll` ·
`vApplicationGetTimerTaskMemory` (**output params** — H3) · plus `taskDISABLE_INTERRUPTS` via
`configASSERT`.

**Must NOT appear as call edges** (these are macros or config-excluded):
`vQueueAddToRegistry` (registry size 0) · `vApplicationDaemonTaskStartupHook` (hook off) ·
all `trace*` · `mtCOVERAGE_TEST_MARKER` · `listLIST_IS_EMPTY` ·
`listGET_OWNER_OF_HEAD_ENTRY` · `listGET_ITEM_VALUE_OF_HEAD_ENTRY` · `listSET_LIST_ITEM_VALUE` ·
`listSET_LIST_ITEM_OWNER` · `listIS_CONTAINED_WITHIN` · `listGET_LIST_ITEM_VALUE` ·
`taskENTER_CRITICAL` / `taskEXIT_CRITICAL` · `portBASE_TYPE_ENTER_CRITICAL` /
`portBASE_TYPE_EXIT_CRITICAL` · `taskYIELD_WITHIN_API` · `configCONTROL_INFINITE_LOOP`.

> **Second-sharpest check.** Treating these 15+ macros as calls would inflate the external-call
> count by roughly **2×** and generate stubs for things that are not functions. Both directions are
> failures: missing `&prvTimerTask` under-reports; counting `listLIST_IS_EMPTY` over-reports.

---

## 6. Comparison protocol

Run **after** this document is reviewed. The order is deliberate — cheap, high-signal checks first,
so a fundamental discrepancy is found before effort goes into detail.

| Step | Compare | Ground truth | Failure means |
|---|---|---|---|
| 1 | Function count | 28 compiled / 4 excluded | preprocessor or config handling is wrong — **stop, nothing downstream is meaningful** |
| 2 | Static-storage objects | 9 (6 file + 3 block) | block-scope statics missed (B2) |
| 3 | Internal call edges | 17 direct | edge extraction |
| 4 | Indirect call sites | 3 | F3 |
| 5 | Address-taken + reachability | `prvTimerTask` reachable | F4 — expect 4 functions wrongly dead |
| 6 | External call list | 16, none from the excluded list | F11/F12 — macro-as-call |
| 7 | Branch totals | 47 = 31 functional + 16 assert | E2/WI-36 |
| 8 | Conditions vs branches | 35 vs 31 | D2 short-circuit handling |
| 9 | Switch outcomes | 5 (not 9) | D4 |
| 10 | Per-function requirements | §4 tables | generation quality |

**Recording rule:** every mismatch is logged as `MATCH` / `MISS` / `EXTRA` / `WRONG` with the
ground-truth line, **before** any diagnosis. Diagnosis after measurement, never during — the WI-37
lesson.

---

## 7. Confidence and open questions for the reviewer

**High confidence** (mechanically checkable): function inventory, config exclusions, the 9
static objects (independently confirmed by the `PRIVILEGED_DATA` count), the 17 internal edges,
the 3 indirect sites, the single address-taken function.

**Medium confidence** (definition-dependent): branch and condition totals. They depend on
conventions the engine may reasonably define differently:
- Does an `else { mtCOVERAGE_TEST_MARKER(); }` — an empty else — count as a branch? **I counted the
  `if` once, not the empty else separately.**
- Is `configASSERT` one branch or two (taken/not-taken)? **I counted one.**
- Does a `switch` count as 1 branch or N? **I counted it separately from the 31.**

A mismatch on these is a **convention difference, not necessarily a defect** — resolve the
convention before recording a finding.

**Open questions:**
1. Are the totals (47 / 31 / 16) counted the way you want them counted?
2. Should config-excluded functions be *absent* from engine output, or *present and marked
   excluded*? I assumed absent.
3. `prvTimerTask` is reachable only via its address. Should an engine generate tests for it,
   given it never returns?
4. Is `xTimerCreateStatic`'s unreachable false arm worth reporting as a coverage-impossible
   branch, or ignored?

---

## 8. RESULTS — first comparison run

Ground truth above was written and frozen **before** any engine output was seen. Nothing in §0–§7
has been edited since; corrections to it are recorded here instead, so the record shows what the
manual analysis actually got wrong.

### Summary

| Step | Check | Ground truth | Engine | Verdict |
|---|---|---|---|---|
| 1 | Functions compiled | 28 | 28 | **MATCH** (after a CLI fix, below) |
| 1 | Config-excluded absent | 4 | 4 | **MATCH** |
| – | Parameter counts | per §4 | all 28 | **MATCH** |
| – | Return types | per §4 | all 28 | **MATCH** |
| 2 | Internal linkage (`static`) | 11 | 0 → 11 | **DEFECT, fixed** |
| 2 | Block-scope statics as globals | 3 | 0 | **GAP, by design** |
| 5 | Address-taken reachability | `prvTimerTask` live | dead | **DEFECT, fixed** |

### D-01 — CLI accepted `-I` and silently discarded it  ·  FIXED

The first run reported **30** functions, including `xTimerPendFunctionCall` and
`xTimerPendFunctionCallFromISR`, which `INCLUDE_xTimerPendFunctionCall == 0` excludes.

**It was not a preprocessor defect.** `EngineCli`'s `functions`, `deps` and `analyze` commands
parsed no `-I` at all. They inferred the include path by treating **every directory containing a
header** as a search directory, collected in a `std::set` — so `examples/coverity/FreeRTOSConfig.h`
(which sets that macro to **1**) beat the requested `examples/template_configuration/` one purely
by alphabetical order.

With explicit `-I` honoured, the count is **28** and all four exclusions are correct. The engine's
preprocessing and config handling were right the whole time.

**Why this is the most important finding of the exercise.** A certification tool must be able to
state exactly which configuration it tested. "Whichever `FreeRTOSConfig.h` sorted first" is not an
answer — and the tool reported two functions that **do not exist in the user's build** as testable,
with no diagnostic. Generating and certifying tests for them would certify code that is not in the
binary.

**This is not confined to the CLI.** `WorkspaceLayout.Derive` in the shipping product does the same
thing, and its own comment concedes it: *"This is INFERENCE, not configuration … known to be
insufficient for projects that select a port or variant."* The severity was understated — it is a
correctness issue, not a missing convenience. Recorded as **WI-38** (see roadmap).

**Fixed here:** explicit `-I` now wins outright, and when no `-I` is given the tool **says** the
path was inferred instead of implying it was chosen.

### D-02 — `is_static` was never computed  ·  FIXED

Every function in every corpus reported **external** linkage. The field existed in
`AnalyzedFunction`, the ABI exposed it, the CLI printed a column for it — and nothing ever assigned
it. All 11 of this file's `prv*` helpers were reported as externally linkable.

It is not cosmetic: a `static` function cannot be called from a driver in a separate translation
unit, so linkage decides whether a harness can reach the unit under test, and certification
reporting distinguishes public API from internal helpers.

One line in `engine_facade.cpp`, from data the analyser already computed. After: **11/11**, and the
set matches §4 exactly. Regression test in `test_m18_abi.cpp`.

### D-03 — a function reachable only via its address was classified dead  ·  FIXED

**Predicted in §5 before measurement, then confirmed.** `compute_reachability` rooted only
non-static functions and walked only `direct_callees`. `FunctionInfo::address_taken` existed but
was never consulted.

`prvTimerTask` is static and only ever `&prvTimerTask`, so it was dead — and it is the sole caller
of `prvGetNextExpireTime`, `prvProcessTimerOrBlockTask` and `prvProcessReceivedCommands`, so all
four were dead. **4 of 28 functions (14%)**, silently: nothing errors, they simply never get tests.

Fixed by seeding address-taken functions into the reachability worklist — **but not into
`reachable_roots`**, which stays the externally-callable entry surface. A static callback is live,
not an entry point; the regression test encodes that distinction.

### GAP-01 — block-scope statics are not tracked as globals

`prvSampleTimeNow` reads and writes `xLastTime`; the engine reports 0 reads, 0 writes.
**Predicted as B2 in the taxonomy.**

Unlike D-02/D-03 this is **by design**, not an oversight: `FunctionInfo::reads_globals` is
documented as *"file-scope vars read"*. But the consequence is real — `xLastTime` makes
`prvSampleTimeNow` order-dependent, and `vTimerResetState` does not reset it, so tests of it are
unsound without explicit handling. Left open deliberately; it needs a design decision, not a patch.
Recorded as **WI-39**.

### Corrections to this document's own ground truth

Both found by the comparison. The manual analysis was wrong, not the engine:

1. **`xTimerCreateTimerTask` reads 2 globals, not 1.** §4 lists only `xTimerQueue`; it also reads
   `xTimerTaskHandle` at `:303`. Engine correct.
2. **`prvCheckForValidListAndQueue` writes 3 globals, not 5–7.** §4 counted
   `vListInitialise(&xActiveTimerList1)` as a write to that list. Passing an address is a **read**
   of the pointer, and any write happens in the callee. Engine's 3 reads / 3 writes is the more
   defensible convention. This is a **convention difference the ground truth got wrong**, and
   exactly the class §7 warned about.

### What this exercise cost and returned

Two engine defects and one CLI defect, all silent, none of which any existing test could have
caught — because every one of them is an **absence**: a function not marked static, a function not
reached, a configuration not chosen. The suite was green throughout, before and after.

That is the same shape as WI-37. The recurring lesson is now evidenced three more times: **this
codebase's characteristic failure is producing less than it should, quietly.** Tests assert what is
present; almost nothing asserts what is missing. An independent ground truth is currently the only
instrument that detects it.

**Status after this run:** native suite **4389 passed, 0 failed**, exit 0, 90.4s (SAS sweeps off by
default).

---

## 9. RESULTS — protocol completed (steps 3, 4, 6–10)

### Summary

| Step | Check | Ground truth | Engine | Verdict |
|---|---|---|---|---|
| 3 | Internal call edges | 17 | **17, identical set** | **MATCH** |
| 4 | Indirect call sites | 3 | 4 → **3** | **DEFECT, fixed** (metric conflation) |
| 5 | Reachable functions | 28 | **28** | **MATCH** (after D-03) |
| 5 | Recursion / cycles | none | `recursive=0` | **MATCH** |
| 6 | Distinct external calls | "16" | **19** | **ground truth WRONG** ×3 |
| 7 | Total branches | "47" | **48** | **convention difference** |
| 7 | Total loops | "19+1" | **21** | **MATCH** (GT arithmetic was wrong) |
| 9 | Switch statements | 1 | 1 | **MATCH** |
| 9 | Switch outcomes | 5 | **10** (9 labels + default) | **over-generation** |
| 10 | Requirements, 28 functions | — | **184** | baseline recorded |
| – | Source line of a plan | real line | **0** → real | **DEFECT, fixed** |

### Step 3 — call graph: exact match

All **17** internal edges, identical set, including the easily-missed public→public edge
`uxTimerGetReloadMode → xTimerGetReloadMode`. `recursive=0` confirms the DAG claim. With D-03 fixed,
`reachable=28` — all functions live.

**This is the strongest result in the exercise.** Direct call-graph construction is correct.

### D-04 — `indirect_calls` conflated two unrelated facts  ·  FIXED

Engine reported 4 indirect sites; the source has 3. The 4th was not a parsing error — the counter
folded together:

- **indirect** — the code calls through a pointer/member/expression (a property of *the code*)
- **unresolved** — a plain `name(...)` we could not tie to a function symbol (a property of *our
  analysis*, and usually a symptom of a wrong include path)

A probe confirmed intra-function `#if` exclusion works correctly, ruling out the obvious
explanation before the real one was found.

Split into `indirect_calls` and a new `unresolved_calls` (**ABI minor 14 → 15, append-only**).
Result: `indirect=3, unresolved=1` — ground truth matches exactly.

**Why it mattered beyond the count:** unresolved calls are the primary *symptom* of WI-38. Folding
them into a number users read as "this code uses callbacks" hid the single most actionable
diagnostic the analyser produces.

### D-05 — every test plan reported source line 0  ·  FIXED (partially)

`cdi_plan_info.source_line` was **0 for every function in every file**, so the UI had no location
to navigate to. Spans carry byte offsets only and `start_line` stays 0 until
`SourceManager::resolve_lines` derives it — the analyze path does this, the plan path read it raw.
No test covered the plan ABI's location fields, which is why it survived.

Fixed; lines now resolve. **Remaining limitation, honestly stated:** the anchor is the function's
**opening brace**, not its signature line (553→554, 1089→1090, 336→**341**). Root cause is shared
with the 1-byte source slice below and is *not* fixed.

### GAP-02 — `Decl` spans are a single token

`Parser::new_decl` sets `d->span = tok().span` and never extends it, so a function's span covers
one token. Consequences: the plan's source slice is **1 byte** (`source_bytes=2`) for every
function, and D-05's line anchors imprecisely.

**Not fixed: the frontend is frozen**, and this needs a design decision rather than a patch. It is
now a *measured corpus defect*, which is the stated bar for reopening it.

### Step 6 — the ground truth was wrong, in three ways

Engine 19 distinct externals vs a claimed 16. Reconciled name by name, **the engine is right**:

1. **Three names were macro aliases.** `xQueueSendToBack` → `xQueueGenericSend`,
   `xQueueSendToBackFromISR` → `xQueueGenericSendFromISR`, `xQueueCreateStatic` →
   `xQueueGenericCreateStatic`. The engine names the function that is actually called.
2. **`taskENTER_CRITICAL`/`taskEXIT_CRITICAL` were wrongly excluded.** §5 listed them under "must
   NOT appear as call edges" because they are macros. They expand to real `vPortEnterCritical()` /
   `vPortExitCritical()` calls that genuinely need stubs. *The macro is not a call; what it expands
   to is.* Conflating those two statements was the error.
3. **The list contained 17 entries while the text said 16.**

Same lesson as VAL-02's `branches=3`: **the engine analyses post-preprocessing reality; the manual
analysis read the pretty source.**

### Step 7 — branches: a convention difference, not a defect

Engine **48**, ground truth table **50**. Per-function agreement is exact except two:
`prvReloadTimer` and `prvSwitchTimerLists`, where GT counted the `while` condition as a branch and
the engine counts it under `loops`. The engine's convention avoids double-counting and is the
better one. §7 predicted exactly this class of disagreement.

Loops: **21 = 21**, exact.

The document's stated totals (31 functional + 16 assert = 47, and 19 loops) were **arithmetic
errors against its own per-function table**, which gives 33 + 17 = 50 and 21. Recorded rather than
quietly corrected.

**The headline finding survives and is now measured, not estimated:**
**17 of 48 branches (35%) and 17 of 21 loops (81%) are generated by `configASSERT`.** A coverage
figure over that denominator is arithmetically right and practically meaningless. This is WI-36,
quantified.

### Step 9 — switch: correct but over-generating

`selector in {1, 6, 2, 7, 3, 8, 4, 9, 5, default}` — **10 tests for 5 distinct outcomes.** The
enum constants resolve correctly, and every label is covered, so this is not wrong. But
fall-through grouping is not detected, so it generates 2× the tests for identical coverage.
Recorded as **WI-40** (test-count efficiency, not correctness).

### Step 10 — requirements baseline

**184 requirements across 28 functions** (min 1 `uxTimerGetReloadMode`, max 16
`prvProcessReceivedCommands`). Recorded as a baseline for future comparison; per-requirement
quality assessment is VAL-03's job, not this document's.

---

### Step 2 — globals: file-scope exact, block-scope confirmed missing

Engine reports **7**; ground truth said 9. Enumerated by name, both are explained:

| Engine global | Ground truth | |
|---|---|---|
| `xTimerTaskHandle`, `xActiveTimerList1`, `xActiveTimerList2`, `pxCurrentTimerList`, `pxOverflowTimerList`, `xTimerQueue` | the 6 file-scope objects | **MATCH, exactly** |
| `xInsideInterrupt` (`defined=0`) | not in GT | correct — an **external** global from the port header, also counted in `ext_globals=1` |
| — | `xLastTime`, `xStaticTimerQueue`, `ucStaticTimerQueueStorage` | **MISSING** — the 3 block-scope statics |

So project-defined file-scope globals are **6/6 exact**. GT's "9" wrongly merged two categories the
engine models separately; the real check is 6 found + 3 missing.

**WI-39 is worse than "not tracked", and `prvSampleTimeNow` shows why.** The engine reports
`GLOBALS in=0 out=0` and an oracle of *"deterministic ONCE the stubs are configured"*. That claim
is **false**: `xLastTime` carries state between calls, so identical stub configuration yields a
different result on the second call. A golden baseline recorded on call 1 fails on call 2 — the
engine is not merely missing state, it is **asserting a determinism that does not hold**.

### Step 8 — conditions: exact match

**4 compound-condition sites, and the same four functions**: `xTimerGenericCommandFromTask`,
`xTimerGenericCommandFromISR`, `prvProcessTimerOrBlockTask`, `prvInsertTimerInActiveList`
(`bool=1` each). Short-circuit operands are tracked correctly and reported separately from
branches. An earlier reading of "`bool=0` everywhere" was sampling functions that genuinely have
none.

### Step 10 — per-function requirements: the specimens behave as predicted

**`prvSwitchTimerLists` — exact match on the hardest oracle case.** GT called it "the cleanest
global-oracle specimen: no params, no return, entire observable effect is the pointer swap". Engine:
`GLOBALS in=2 out=2`, oracle *automatically-verifiable*, and two `[global-state]` requirements
naming `pxCurrentTimerList` and `pxOverflowTimerList`. Global-state oracles work.

### Step 3 (types) — exact match

| Type | GT members | Engine |
|---|---|---|
| `tmrTimerControl` (`Timer_t`) | 6 (`uxTimerNumber` excluded, trace off) | **6** |
| `tmrTimerParameters` | 2 | **2** |
| `tmrCallbackParameters` | 3 (declared but never instantiated in this config) | **3** |
| `tmrTimerQueueMessage` | 2 (`xMessageID` + union `u`) | **2** |

Config-dependent struct layout (C12) is handled correctly: the trace-only member is absent.

### D-06 — the size-prefixed ABI contract was nominal, not real  ·  FIXED

**Found by consequence, not by inspection.** Adding `unresolved_calls` (D-04) crashed the managed
test host with an `AccessViolationException`. The new field was not the bug; it was the first thing
to *expose* one.

`cdi_project_get_analysis_summary` did three incompatible things:

1. `memset(out_summary, 0, sizeof(*out_summary))` — cleared the full **native** struct, ignoring the
   caller's size entirely;
2. wrote `out_summary->size` on its first line, **then** "validated" against that same field — a
   guard that could never fail;
3. wrote every field unconditionally.

Meanwhile the managed caller did `new AnalysisSummaryNative()` and **never set `Size`**, passing 0.

While the two layouts matched byte-for-byte this was harmless. The first append-only growth wrote 4
bytes past the end of the managed struct and killed the process — **precisely the failure the size
prefix exists to prevent.**

**Fixed on both sides:** the engine captures the caller's size *before* writing, bounds the memset
by it, writes each field only if it lies wholly within the caller's buffer, and reports back the
bytes actually populated; the managed caller now sets `Size`. A caller passing 0 is bounded at the
minor-14 layout, since every such caller in this repo was built against it.

**Regression test:** `M18: the analysis summary writes nothing beyond the caller's declared size` —
poisons an oversized buffer, declares a *pre-minor-15* size, and asserts not one byte past it was
touched. This guards the **whole append-only contract**, not one field.

> **The lesson worth keeping.** ABI safety here rested on an invariant nobody was checking, and
> "MINOR is additive, always backward compatible" was true of the *header* and false of the
> *implementation*. It survived 14 minor versions because no growth had ever been exercised against
> an older consumer in the same build. **A contract with no test is a comment.**

---

## 9b. FINAL SCORECARD — does the engine match this document?

**16 of 19 checkable properties now match exactly. 2 remain genuine engine gaps. 1 is an unresolved
counting convention.** (Was 14/19 before the WI-39 and WI-41 fixes.) Measured fresh after all fixes, not carried forward from earlier runs.

| # | Property | Ground truth | Engine | Verdict |
|---|---|---|---|---|
| 1 | Functions compiled | 28 | 28 | **MATCH** |
| 2 | Config-excluded functions | 4 absent | 4 absent | **MATCH** |
| 3 | Internal linkage (`static`) | 11 | 11 | **MATCH** |
| 4 | Internal call edges | 17 | 17, identical set | **MATCH** |
| 5 | Indirect call sites | 3 | 3 | **MATCH** |
| 6 | Reachable functions | 28 | 28 | **MATCH** |
| 7 | Recursion / cycles | none (DAG) | `recursive=0` | **MATCH** |
| 8 | Compound conditions | 4, named functions | 4, same functions | **MATCH** |
| 9 | Switch statements | 1 | 1 | **MATCH** |
| 10 | Switch outcomes | 5 | 5 | **MATCH** |
| 11 | Type member counts | 6 / 2 / 3 / 2 | 6 / 2 / 3 / 2 | **MATCH** |
| 12 | Loops (total) | 21 | 4 authored + 17 defensive | **MATCH** |
| 13 | Assert-generated branches | 17 | 17 | **MATCH** |
| 14 | File-scope globals | 6 | 6 defined | **MATCH** |
| 15 | Block-scope statics | 3 | 3 | **MATCH** — WI-39 fixed |
| 16 | Source line anchor | signature line | signature line | **MATCH** — WI-41 fixed |
| 17 | Source slice | whole function | whole function | **MATCH** — WI-41 fixed |
| 18 | **`xTriggerLevel < xLength` boundary** | expected | **absent** | **MISMATCH — WI-43** |
| 19 | Authored branches | **33** (§4 table) / **31** (§4 total) | 31 | **UNRESOLVED CONVENTION** |

### On #19 — this document contradicts itself

§4's per-function table sums to **33** authored branches; §4's stated total says **31**. The
difference is exactly the two `while` conditions in `prvReloadTimer` and `prvSwitchTimerLists`: the
table counted them as branches, the total did not. The engine counts them under `loops`.

So the engine agrees with the document's **total** and disagrees with its **table**, and the
document was never self-consistent. Open question §7.1 is the one that decides it, and it is a
convention to choose, not a defect to fix. My recommendation: the engine's convention — a loop
condition belongs to the loop, and counting it twice inflates every coverage denominator.

### Properties the ground truth never predicted

Not failures of either side; gaps in the document, recorded so the next revision closes them:

- **`unresolved_calls = 1`** — one call in timers.c does not resolve to a symbol. The document has
  no expectation for it, and the specific call has not been identified.
- **`ext_globals = 1`** (`xInsideInterrupt`, from the port header) — §2 enumerated only globals
  *defined* in timers.c and never said what should happen to externally-declared ones.
- **Requirement count fell 184 → 166** after WI-36 and WI-40 (meaningless infinite-loop
  requirements removed, switch labels grouped). Fewer and better, but §4 set no expectation, so
  this is an unvalidated improvement rather than a confirmed one.

---

## 10. Verdict

**What is correct:** function inventory, config exclusions, all 28 parameter counts and return
types (including a macro-generated signature), all 17 call-graph edges, indirect-call detection,
loop counting, switch detection, branch counting under a defensible convention.

**What this exercise found:** 7 defects — WI-38 (inferred include path), `is_static` never
computed, address-taken functions classified dead, indirect/unresolved conflation, plan source line
0, single-token Decl spans, and the size-prefixed ABI contract being unenforced. **All seven were
silent.** The suite was green before and after every one of them.

**What the ground truth got wrong:** 5 of its own claims (external-call names ×3, two arithmetic
totals, one branch convention). A ground truth that is never wrong is being written to match the
tool. Recording its errors is what keeps the next one honest.

**Protocol status: all 10 steps complete.** Tier 2 specimens run separately in
[GT-specimens.md](GT-specimens.md), where T2-A closed WI-32 as a phantom work item — the single
most valuable outcome of the entire exercise, because it was the roadmap's stated top priority.

**Suites:** native **4407 passed, 0 failed** (exit 0, SAS sweeps off by default); managed
**243 passed, 0 failed** (exit 0).
