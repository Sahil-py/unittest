# VAL-03 — manual analysis (FROZEN before the generator was run)

**Subject:** `xQueueGenericReset` — `FreeRTOS-Kernel-main/queue.c:303`
**Signature:** `BaseType_t xQueueGenericReset( QueueHandle_t xQueue, BaseType_t xNewQueue )`
**Compiler scope:** GCC. **Config:** `examples/template_configuration`, `configASSERT` **defined**.

**This file was written and frozen before running the engine.** Findings from the comparison go in
the results document, never back into this one. Once the tool's answer is visible it is very hard
not to rationalise the manual count toward it — the order is the control.

---

## Why this function

VAL-02's review asked for a function with a **returning** guard, to complete the WI-33 taxonomy
(no guard / returning guard / halting guard). This one has **both kinds in the same body**, and they
interact — which is more than the taxonomy currently models.

Verified in the configuration before selecting it: it is **not** inside any `#if` (unlike
`xQueueCRSend`, which `configUSE_CO_ROUTINES == 0` removes entirely).

## Structure

```c
BaseType_t xReturn = pdPASS;
Queue_t * const pxQueue = xQueue;          // CONST ALIAS of the parameter (the WI-35 shape)

configASSERT( pxQueue );                                            // [G1] HALTING guard

if( ( pxQueue != NULL ) &&
    ( pxQueue->uxLength >= 1U ) &&
    ( ( SIZE_MAX / pxQueue->uxLength ) >= pxQueue->uxItemSize ) )   // [G2] RETURNING guard
{
    taskENTER_CRITICAL();
    ... if( xNewQueue == pdFALSE ) { if( !empty ) { if( removed ) yield; } }
        else { vListInitialise x2 }
    taskEXIT_CRITICAL();
}
else { xReturn = pdFAIL; }

configASSERT( xReturn != pdFAIL );                                  // [G3] HALTING guard
return xReturn;
```

## THE PREDICTION THIS VALIDATION EXISTS TO TEST

**G2's error return is unreachable while `configASSERT` is enabled.**

The function validates its argument, sets `xReturn = pdFAIL`, and then asserts
`xReturn != pdFAIL` — which halts. So in this configuration the "returning guard" **never returns**;
it falls into a halting guard three lines later. `pdFAIL` is only observable in a build with asserts
compiled out.

If that is right, **WI-33's three categories are not properties of the source at all** — the same
guard is "returning" or "halting" depending on configuration. A taxonomy that classifies guards
statically would label G2 "returning" and be wrong for every assert-enabled build, which is every
debug build.

Stated as a prediction, to be confirmed or refuted by measurement — not asserted.

## Manual counts

| Item | Count | Detail |
|---|---|---|
| Parameters | 2 | `xQueue` (pointer/handle), `xNewQueue` (scalar, used as boolean) |
| Functional branches | **4** | G2 validation · `xNewQueue == pdFALSE` · `listLIST_IS_EMPTY` · `xTaskRemoveFromEventList` |
| Defensive branches | **2** | G1, G3 (each `configASSERT`) |
| Total branches | **6** | |
| Loops | **2** | both `for(;;)` inside the asserts — **no authored loop** |
| Compound-condition operators | **2** | the two `&&` in G2 |
| Switches | 0 | |
| Globals read/written | **0** | all state reached through `pxQueue` |

**Externals needing stubs** (macro expansions resolved, not the macro names):
`vPortEnterCritical` · `vPortExitCritical` · `xTaskRemoveFromEventList` · `vListInitialise`.
`listLIST_IS_EMPTY`, `mtCOVERAGE_TEST_MARKER`, `trace*` and `queueYIELD_IF_USING_PREEMPTION`
(empty at `configUSE_PREEMPTION` default) are **macros and must not appear as call edges**.

## Boundaries a competent engineer would test

| # | Input | Why |
|---|---|---|
| 1 | `xQueue == NULL` | G1 halts. **The G2 `pxQueue != NULL` operand is therefore dead** — NULL never reaches it |
| 2 | `uxLength == 0` | fails G2 → `pdFAIL` → G3 halts. Also the divide-by-zero the third operand exists to prevent |
| 3 | `uxLength == 1` | minimum passing value |
| 4 | `uxItemSize == SIZE_MAX / uxLength` | last passing value of the overflow check |
| 5 | `uxItemSize == (SIZE_MAX / uxLength) + 1` | first failing value |
| 6 | `xNewQueue == pdFALSE` (0) | selects the unblock path |
| 7 | `xNewQueue != pdFALSE` | selects the list-initialise path |
| 8 | queue's send-list empty vs not | inner branch |
| 9 | `xTaskRemoveFromEventList` returns pdFALSE vs pdTRUE | innermost branch, **stub-driven** |

**Human-expected test count: 9.**

Boundaries 4 and 5 are the interesting ones: the threshold is `SIZE_MAX / pxQueue->uxLength` — a
**computed, non-constant** expression over two member reads. That is WI-43 territory, and I expect
the engine to miss it.

## Oracle

`xReturn` is the only return value, and the post-state is a set of writes through `pxQueue`
(`pcTail`, `uxMessagesWaiting`, `pcWriteTo`, `pcReadFrom`, `cRxLock`, `cTxLock`). No globals, so
nothing needs resetting between tests — **no carried state**, unlike `prvSampleTimeNow`.

Correct classification: **stub-driven**. `xTaskRemoveFromEventList` decides the innermost branch, so
results are deterministic only once that stub is configured.

## Predictions (recorded so they can be scored)

| # | Prediction | Basis |
|---|---|---|
| P1 | The `pdFAIL` path is unreachable with asserts enabled | G3 asserts what G2 just set |
| P2 | Engine reports **4 authored + 2 defensive** branches | WI-36 recognises halting guards structurally |
| P3 | `bool = 2` | two `&&` operators in G2 |
| P4 | Loops: **0 authored, 2 defensive** | no authored loop exists |
| P5 | `pxQueue->uxLength` boundary IS drivable | WI-35 (alias) + WI-32 (member paths) both work now |
| P6 | The `SIZE_MAX / uxLength` threshold is **missed** | non-constant operand — WI-43 |
| P7 | Globals in/out = **0** | no file-scope state touched |
| P8 | Oracle = stub-driven | one external decides a branch |

---

## STOP — this document is frozen

Results, root cause and roadmap impact go in `VAL-03-results.md`.
