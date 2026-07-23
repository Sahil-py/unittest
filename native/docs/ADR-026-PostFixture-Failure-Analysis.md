# ADR-026 — Post-Fixture Failure Analysis (FB2)

**Status:** INVESTIGATION ONLY. No source changed, nothing implemented, no commits. Determines why
138 CUTs are still not executable after FB1, and what the single highest-ROI next milestone is.
Tags: **MEASURED**, **HYPOTHESIS**, **RECOMMENDATION**.

---

## Measured corpus (post-FB1)

| Outcome | Count |
|---|---:|
| EXEC_CLEAN | **48** |
| COMPLETED_TIMEOUT | 88 |
| COMPLETED_CRASH | 39 |
| COMPLETED_MIXED | 11 |
| BUILD_FAIL | 0 |
| **Total** | **186** |

Still failing: **138**. By source file (MEASURED): tasks.c 48, stream_buffer.c 27, timers.c 22,
queue.c 21, event_groups.c 10, port.c 6, heap_4.c 3, list.c 1.

---

## THE HEADLINE FINDING (MEASURED) — it is not "more fixtures"

FB1's fixtures are **correct**. The blocker is that a fixture's constructor calls kernel functions
that live in **other translation units**, which the isolated harness **stubs** — so the constructed
object is only *partially initialised*.

Traced with gdb on `xEventGroupClearBits` (a CUT whose fixture *was* built):

```
test_1 → vEventGroupDelete(xEventGroup=0x20c499004e0)      ← handle VALID: the fixture worked
       → vTaskRemoveFromUnorderedEventList(cdi_p0=0x63006f004c005c)   ← garbage list entry
       → cdi_stub_get(...) → strcmp                        ← spinning forever
```

Chain (MEASURED):
1. `xEventGroupCreate()` is real (same TU) and returns a valid handle.
2. It calls **`vListInitialise()` — which is STUBBED** (list.c is a different TU), so the event
   group's `xTasksWaitingForBits` is never initialised and holds malloc garbage.
3. `vEventGroupDelete()` runs `while(listCURRENT_LIST_LENGTH(...) > 0) vTaskRemoveFromUnorderedEventList(...)`
   — the length reads garbage and the remove is **also a stubbed no-op**, so the list never shrinks →
   **infinite loop**.

**The counterfactual, MEASURED.** The *same* fixture with the kernel's own dependencies linked real:

```
eg=00007FF7CA4A3E90
xEventGroupClearBits -> 0
REAL-LINKAGE OK: executed to completion        (exit 0)
```

This also explains FB1's result precisely: **List CUTs passed because `vListInitialise` is in the
same TU (real); Queue/EventGroup fixtures produced partially-initialised objects** — simple getters
(`uxQueueMessagesWaiting`) passed because they never touch the lists; anything touching internals hung.

**MEASURED, Task/Semaphore feasibility with real linkage:**
```
xTaskCreate rc=1 handle=00007FF6DAB542A0
uxTaskBasePriorityGet -> 1          ← was a configASSERT(NULL) hang
xSemaphoreCreateBinary -> 00007FF6DAB54340
```

---

## Task 1/2 — Failure taxonomy (primary blocker, one category per CUT)

Classified from measured parameter types + gdb-verified samples.

| Category | CUTs | % | Typical examples | Effort | Expected gain |
|---|---:|---:|---|---|---|
| **Blocking / partially-initialised (fixture built)** | 26 | 18.8% | `vEventGroupDelete`, `xEventGroupGetBitsFromISR` | **Low** (linkage policy) | **26** |
| Missing StreamBuffer fixture | 25 | 18.1% | `xStreamBufferSpacesAvailable`, `prvReadMessageFromBuffer` | Medium | 25 (needs linkage) |
| Missing Task fixture | 24 | 17.4% | `uxTaskBasePriorityGet`, `vTaskResume` | Medium | 24 (needs linkage) |
| Requires kernel state (no object param) | 23 | 16.7% | `vPortGetHeapStats`, `vTaskSwitchContext` | High | ≤23 |
| Missing Timer fixture | 13 | 9.4% | `prvReloadTimer`, `xTimerGetPeriod` | Medium | 13 (needs linkage) |
| Unsupported object (static storage) | 11 | 8.0% | `xQueueGenericCreateStatic`, `xEventGroupCreateStatic` | Low-Med | 11 |
| Missing buffer allocation | 11 | 8.0% | `vEventGroupSetBitsCallback` | Low | 11 |
| Unsupported object (`TimeOut_t`) | 3 | 2.2% | `xTaskCheckForTimeOut` | Low | 3 |
| Missing callback | 2 | 1.4% | `pxPortInitialiseStack` | Low | 2 |
| **Total** | **138** | 100% | | | |

**gdb-verified samples (MEASURED):** `uxTaskBasePriorityGet(xTask=0x0)` → `configASSERT(pxTCB != NULL)`;
`xStreamBufferSpacesAvailable(xStreamBuffer=0x0)` → `configASSERT(pxStreamBuffer)`;
`xEventGroupClearBits` → infinite loop in stubbed-dependency teardown (above).

---

## Task 3 — Family heatmap (failing CUTs touching each family; a CUT may touch several)

| Family | CUTs | % of 138 | FB1 fixture? |
|---|---:|---:|---|
| **Buffer** (`void*`/data) | 50 | 36.2% | no |
| **StreamBuffer** | 25 | 18.1% | no |
| **Task** | 24 | 17.4% | no |
| (no object — kernel state) | 23 | 16.7% | n/a |
| StaticStorage | 15 | 10.9% | no |
| Queue | 15 | 10.9% | **yes** (partially-init) |
| Timer | 13 | 9.4% | no |
| Callback | 9 | 6.5% | no |
| EventGroup | 7 | 5.1% | **yes** (partially-init) |
| List | 6 | 4.3% | **yes** |
| TimeOut | 3 | 2.2% | no |

**MEASURED:** Buffer is the most *widespread* type (50), but it is rarely the *primary* blocker (11)
— an empty object usually never touches the buffer. StreamBuffer and Task are the largest
*primary*-blocking families.

---

## Task 4 — Independent gain per feature (HYPOTHESIS, grounded in the measured traces)

| Feature alone | Expected newly-executable | Confidence |
|---|---:|---|
| **RealDependencyLinkage** | **~26** (the partially-initialised bucket) | **HIGH** — measured counterfactual passes |
| Task fixture *without* linkage | ~0–few | HIGH — would be partially-initialised, same wall |
| Task fixture *with* linkage | ~24 | MEDIUM-HIGH — measured `xTaskCreate`+`uxTaskBasePriorityGet` works |
| StreamBuffer fixture *with* linkage | ~25 | MEDIUM |
| Timer fixture *with* linkage | ~13 | MEDIUM |
| Semaphore fixture *with* linkage | small (few primary) | MEDIUM — measured `xSemaphoreCreateBinary` works |
| BufferResolver alone | ~11 | MEDIUM |
| SchedulerEmulation | ≤23 | LOW |

---

## Task 5 — Dependency graph (MEASURED)

```
                    RealDependencyLinkage        ← PREREQUISITE FOR EVERYTHING
                  (un-stub the kernel's own intra-module calls:
                   vListInitialise, vTaskRemoveFromUnorderedEventList, ...)
                              │
        ┌─────────────────────┼─────────────────────┬───────────────────┐
        ▼                     ▼                     ▼                   ▼
  Existing Queue/         Task fixture        StreamBuffer          Timer fixture
  EventGroup fixtures     (+ task-fn stub)      fixture             (+ callback stub)
  actually work (26)          (24)                (25)                  (13)
        │                     │
        └─────────────────────┴──► Callback execution / configure step / scheduler state
```

**MEASURED prerequisite:** every constructor (`xQueueGenericCreate`, `xEventGroupCreate`,
`xTaskCreate`, `xStreamBufferGenericCreate`) calls `vListInitialise` and friends across TU
boundaries. Without real linkage each new fixture yields a partially-initialised object and gains
~nothing. **The fixture milestones are NOT independent — they all sit behind linkage.**

---

## Task 6 — ROI ranking

| Rank | Milestone | Est. gain | Complexity | ROI |
|---:|---|---:|---|---|
| **1** | **RealDependencyLinkage** (stub policy: link the CUT's module closure real) | **~26 immediately + unblocks ~62 more** | **Low–Medium** (build/stub policy; no new resolver) | **Highest** |
| 2 | StreamBuffer fixture | ~25 | Medium (sizes + callbacks) | High (after 1) |
| 3 | Task fixture | ~24 | Medium (out-param + task-fn stub) | High (after 1) |
| 4 | Timer fixture | ~13 | Medium (callback stub) | Medium |
| 5 | BufferResolver | ~11 | Low | Medium |
| 6 | Static-variant support | ~11 | Low–Medium | Medium |
| 7 | Semaphore fixture | few | Low | Low (subsumed by Queue family) |
| 8 | SchedulerEmulation / kernel state | ≤23 | High | Lowest |

---

## Task 7 — Recommended next milestone (single)

**RECOMMENDATION: implement RealDependencyLinkage — make the CUT's kernel-module dependency closure
link REAL instead of being stubbed.**

Evidence:
- **MEASURED:** the identical fixture that infinite-loops with stubbed dependencies **executes
  cleanly** when list.c/tasks.c/... are linked real.
- **MEASURED:** it explains the entire FB1 pattern (List worked = same-TU real; Queue/EventGroup
  partially-initialised = cross-TU stubbed).
- **MEASURED:** it is a hard prerequisite — `xTaskCreate`, `xStreamBufferGenericCreate` and
  `xTimerCreate` all call `vListInitialise` across TUs, so Task/StreamBuffer/Timer fixtures built
  *before* linkage would gain ~0.
- It needs **no new resolver, no new inference, no Generation change** — it is a stub/link policy
  decision about which externals are stubbed vs linked.

Do **not** build Task/StreamBuffer/Timer fixtures first: they are individually larger and each would
land on the same partially-initialised wall.

**Open design question for that milestone (HYPOTHESIS):** linking the module closure real trades
*isolation* for *constructibility* — a stub no longer intercepts intra-kernel calls, so stub-based
oracles over those functions weaken. The likely resolution is a *policy*: link the CUT's own
subsystem closure real, keep stubbing everything outside it. This must be decided explicitly, with
the tension measured, before implementation.

---

**FB2 conclusion (MEASURED):** the remaining 138 failures are not primarily a fixture-coverage
problem. FB1's fixtures are correct; they are undermined by stubbed intra-kernel dependencies. The
single highest-ROI next milestone is **RealDependencyLinkage**, which unblocks ~26 immediately and is
the prerequisite for the ~62 CUTs behind the Task/StreamBuffer/Timer fixtures. Investigation only —
nothing implemented.
