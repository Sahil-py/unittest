# Taxonomy — everything involved in test-case generation and call graphs

Scope: **GCC only** (TASKING unavailable). This is the checklist the manual ground-truth files are
written against, and the checklist engine output is compared against.

Purpose: make omissions *visible*. WI-37 was invisible for months because a requirement that is
never produced looks exactly like a construct that does not exist. An explicit taxonomy converts
"the engine didn't mention it" from silence into a detectable miss.

**Status column meaning** — filled in only after comparing against a manual ground truth:
`MATCH` / `MISS` (engine found less) / `EXTRA` (engine found more) / `WRONG` / `not-yet-compared`.

---

## A. Program structure

| # | Item | Why it matters to test generation | Where specimen lives |
|---|---|---|---|
| A1 | Function inventory (defined in this TU) | The unit under test must exist to be tested | timers.c |
| A2 | Internal linkage (`static`) vs external | Statics are not callable from a driver without inclusion tricks | timers.c (11 static) |
| A3 | Functions excluded by `#if` config | Testing a function the config removes is wasted work | timers.c (4 excluded) |
| A4 | Declarations vs definitions | A prototype is not a testable unit | timers.c (11 fwd decls) |
| A5 | Function defined via macro | `portTASK_FUNCTION(prvTimerTask, pvParameters)` hides the signature | timers.c |
| A6 | Signature: return type, arity, param types | Drives driver code and default argument synthesis | all |
| A7 | `void`-returning functions | No return-value oracle exists; oracle must be state-based | timers.c (9 of 28) |
| A8 | Functions returning a pointer | Oracle must check pointer validity, not just value | `pcTimerGetName`, `pvTimerGetTimerID` |
| A9 | `const`-qualified params | Affects whether a stub may legally mutate | timers.c (many) |

## B. Global and static state

| # | Item | Why it matters | Specimen |
|---|---|---|---|
| B1 | File-scope variables | Must be set up before, and asserted after, a test | timers.c (6) |
| B2 | **Block-scope `static`** | Same lifetime as a global but invisible to file-scope scans; **persists across test cases** | `xLastTime` in `prvSampleTimeNow` |
| B3 | Initialised vs uninitialised globals | Uninitialised implies test order dependence | timers.c: 4 uninit, 2 = NULL |
| B4 | Pointer globals aliasing other globals | `pxCurrentTimerList = &xActiveTimerList1` — writing one changes the other | timers.c |
| B5 | Globals read by a function | Test inputs that are not parameters | see GT-timers |
| B6 | Globals written by a function | Oracle targets; also cross-test contamination | see GT-timers |
| B7 | Global reset requirement between tests | Without it, tests pass or fail depending on order | `vTimerResetState` exists precisely for this |
| B8 | `const` / read-only data | Never needs reset | — |

## C. Types and data shape

| # | Item | Why it matters | Specimen |
|---|---|---|---|
| C1 | Scalar params | Directly drivable; boundary strategy applies | `xTimerPeriodInTicks` |
| C2 | Typedef'd scalars hiding signedness/width | `TickType_t`, `BaseType_t` — boundary values depend on the real type | all |
| C3 | Pointer-to-struct params (handles) | Need a constructed fixture, not just NULL/non-NULL | `TimerHandle_t` |
| C4 | **Opaque handle typedefs** | `TimerHandle_t` is `struct tmrTimerControl *` — the struct is *private to the .c file* | timers.c |
| C5 | **Double pointers (output params)** | Callee writes through them; oracle must read back | `StaticTimer_t ** ppxTimerBuffer` |
| C6 | Pointer-to-function params | Must synthesise a callable stub with correct signature | `TimerCallbackFunction_t` |
| C7 | `void *` params | No type information to generate from | `pvTimerID` |
| C8 | `const char *` params | String fixtures, NULL-vs-empty distinction | `pcTimerName` |
| C9 | Struct members as predicate operands | Boundary values hide behind `ptr->member` (**WI-32**) | `pxTimer->xTimerPeriodInTicks` |
| C10 | Nested struct members | Deeper reach needed | `xMessage.u.xTimerParameters.pxTimer` |
| C11 | **Unions** | Which member is valid depends on a discriminator field | `DaemonTaskMessage_t.u` |
| C12 | Config-dependent struct layout | Members appear/disappear with `#if` | `uxTimerNumber` (absent here) |
| C13 | Embedded struct (not pointer) | `ListItem_t xTimerListItem` is *inside* `Timer_t` | timers.c |
| C14 | Arrays sized by a config expression | `ucStaticTimerQueueStorage[10 * sizeof(...)]` | timers.c |
| C15 | Enum / `#define` constant sets | Switch-case value sources | `tmrCOMMAND_*` |
| C16 | Bitmask flags in a scalar | Values must be *combinations*, not a range | `ucStatus` |
| C17 | `volatile` | Must not be optimised or cached by a stub | `xSize` in `xTimerCreateStatic` |

## D. Control flow

| # | Item | Why it matters | Specimen |
|---|---|---|---|
| D1 | `if` / `else` branch count | The coverage denominator | all |
| D2 | **Compound conditions (`&&`, `\|\|`)** | 1 branch but N conditions — decision vs condition coverage differ | `(xTimerQueue != NULL) && (xTimer != NULL)` |
| D3 | Short-circuit ordering | The second operand may be unreachable | same |
| D4 | `switch` — case labels vs distinct outcomes | 9 labels can be 5 outcomes (fall-through groups) | `prvProcessReceivedCommands` |
| D5 | `switch` default present/absent | Unhandled-value test | same |
| D6 | `while` loop | 0 / 1 / many iterations | `prvReloadTimer` |
| D7 | `for` loop | same | — |
| D8 | **Infinite loop `for(;;)`** | Not testable as a return; needs a timeout verdict | `prvTimerTask` |
| D9 | Loop whose condition is a call | Iteration count controlled by a *stub* | `while(xQueueReceive(...) != pdFAIL)` |
| D10 | Nested branches | Path count multiplies | `prvInsertTimerInActiveList` |
| D11 | Early return | Multiple exit points | queue.c |
| D12 | `goto` | **Confirmed absent in this corpus** — engine's handling untested here | none |
| D13 | Recursion | **Confirmed absent in timers.c** — untested here | none |
| D14 | Unreachable/defensive `else` | `mtCOVERAGE_TEST_MARKER()` — empty else, inflates branch counts | timers.c (many) |

## E. Guards, asserts, macros

| # | Item | Why it matters | Specimen |
|---|---|---|---|
| E1 | `configASSERT` expanding to a **branch + infinite loop** | Inflates branch and loop counts; a failing assert hangs rather than returns (**WI-36**) | timers.c |
| E2 | **Functional vs defensive branch** | Coverage % is meaningless if the denominator mixes them | timers.c |
| E3 | Guard that returns an error vs one that halts | Decides whether a NULL test is valuable (**WI-33**) | timers.c halts |
| E4 | Macro-expanded control flow | Source line count ≠ branch count | `configASSERT`, `taskENTER_CRITICAL` |
| E5 | Macros expanding to nothing | `mtCOVERAGE_TEST_MARKER()`, `traceTIMER_EXPIRED()` | timers.c |
| E6 | Macro that *is* the loop condition | `configCONTROL_INFINITE_LOOP()` → empty → `for(;;)` | `prvTimerTask` |
| E7 | List access macros hiding member reads | `listGET_OWNER_OF_HEAD_ENTRY` is a pointer chase, not a call | timers.c |
| E8 | Critical-section macros | Must be stubbed or made no-ops on host | timers.c |

## F. Call graph

| # | Item | Why it matters | Specimen |
|---|---|---|---|
| F1 | Direct internal calls (within TU) | Real edges | timers.c (13) |
| F2 | Direct external calls (other TU) | Must be stubbed | timers.c (~16 distinct) |
| F3 | **Indirect calls via function-pointer member** | Invisible to a direct-call-only graph | `pxTimer->pxCallbackFunction(...)` ×3 |
| F4 | **Address-taken function** | `&prvTimerTask` is never called directly — a direct-only graph reports it **dead** | timers.c |
| F5 | Call through a struct member of a *local copy* | Alias tracking needed (**WI-35**) | `pxCallback->pxCallbackFunction` |
| F6 | Public→public internal edge | Easy to miss if only `prv*` are treated as internal | `uxTimerGetReloadMode` → `xTimerGetReloadMode` |
| F7 | Roots (no internal caller) | Entry points | 17 in timers.c |
| F8 | Leaves (no outgoing internal call) | Cheapest to test first | see GT-timers |
| F9 | Cycles / recursion | Affects traversal termination | **none in timers.c — graph is a DAG** |
| F10 | Call depth | Deep chains need many stubs | max 5 in timers.c |
| F11 | Calls inside excluded `#if` blocks | Must NOT appear as edges | `vQueueAddToRegistry` (registry size 0) |
| F12 | Calls to macros that look like functions | Must NOT appear as edges | `listLIST_IS_EMPTY(...)` |
| F13 | Call in a loop condition | Stub must vary across iterations | `xQueueReceive` |
| F14 | Same callee from multiple sites | Edge multiplicity vs distinct edge | `prvProcessExpiredTimer` (2 callers) |

## G. Oracle and verification

| # | Item | Why it matters | Specimen |
|---|---|---|---|
| G1 | Return value observable | Simplest oracle | `xTimerGetPeriod` |
| G2 | Output written through a pointer param | Must read back after the call | `prvGetNextExpireTime` |
| G3 | Global mutated | Assert on globals | `prvSwitchTimerLists` |
| G4 | Struct member mutated via handle | Assert through the handle | `vTimerSetTimerID` |
| G5 | Effect visible only via a stub call | Assert on stub invocation/args | `xTimerGenericCommandFromTask` |
| G6 | Effect only via an indirect callback | Assert the callback fired | `prvProcessExpiredTimer` |
| G7 | **No observable effect** | Honest answer: user assertion required | — |
| G8 | Order-dependent behaviour (block-scope static) | Needs explicit reset or a fixed order | `prvSampleTimeNow` |

## H. Stubs / fixtures

| # | Item | Specimen |
|---|---|---|
| H1 | External function needing a stub | `xQueueReceive`, `vListInsert`, … |
| H2 | Stub whose return drives a loop count | `xQueueReceive` |
| H3 | Stub with an output param | `vApplicationGetTimerTaskMemory` |
| H4 | Stub returning a handle used later | `xQueueCreateStatic` |
| H5 | Allocator stub (`pvPortMalloc`/`vPortFree`) | must model NULL-return |
| H6 | Callback stub matching a function-pointer typedef | `TimerCallbackFunction_t` |
| H7 | Fixture: initialised `List_t` | required by nearly every timers.c test |

---

## Constructs confirmed ABSENT from this corpus

Recorded so their absence is not later mistaken for engine coverage:

| Construct | Evidence |
|---|---|
| `goto` | `grep -c "goto " *.c` → no file with a non-zero count |
| Recursion | no self- or mutual-recursive path in timers.c (call graph is a DAG) |
| Variadic functions | only `stream_buffer.c` matches `...`, and not as a definition |
| C++ constructs | C corpus |

**Consequence:** engine behaviour on these is **unvalidated**, not "working". Do not claim support.
