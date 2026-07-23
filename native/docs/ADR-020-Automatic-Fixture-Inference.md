# ADR-020 — Automatic Fixture Inference (EM2 Investigation)

**Status:** INVESTIGATION / DESIGN. No source changed, nothing implemented, no fixtures generated.
Determines how much of fixture creation can be inferred automatically from the existing program
model before implementation begins. Every conclusion is tagged **MEASURED**, **HYPOTHESIS**, or
**RECOMMENDATION**.

Population: the 154 failing CUTs (COMPLETED_CRASH 47 + COMPLETED_TIMEOUT 93 + COMPLETED_MIXED 14).
Evidence: engine-resolved parameter types for all 154, corpus constructor discovery, and a live
proof-of-concept.

---

## Grounding proof-of-concept (MEASURED)

`xQueueReceive` — a CUT that **hung indefinitely** on a NULL handle (configASSERT `for(;;)`) — was
run with its object built by the in-TU constructor:

```c
QueueHandle_t q = xQueueCreate(4, sizeof(int));   // inferred SETUP  (constructor pairing)
BaseType_t r = xQueueReceive(q, &buf, 0);         // the CUT      -> returns 0 (errQUEUE_EMPTY)
vQueueDelete(q);                                  // inferred TEARDOWN
// -> "executed to completion (no hang, no crash)", exit 0
```

**MEASURED:** constructing the object with the constructor already present in the translation unit
converts a hung CUT into an executed one. This is the whole EM2 thesis, proven on a real CUT.

**MEASURED (linkage note):** the fixture pulled in the constructor's dependency graph (queue → task
→ list → heap → port → timers) plus FreeRTOS application hooks
(`vApplicationStackOverflowHook`, ...). A generated fixture must link/stub that closure.

---

## Task 1 — Object inventory (MEASURED)

Engine-resolved parameter types across the 154 failing CUTs (top object/handle types; scalars
omitted — those already drive validly and are why the 32 EXEC_CLEAN pass):

| Type | Storage / ownership | ~CUTs |
|---|---|---|
| `StreamBufferHandle_t` (+`StreamBuffer_t*`) | opaque heap handle | ~21 |
| `QueueHandle_t` (+ `const`, `Queue_t*`) | opaque heap handle (also Semaphore) | ~24 |
| `TaskHandle_t` (+ `const`, `TCB_t*`) | opaque heap handle | ~23 |
| `TimerHandle_t` (+`Timer_t*`) | opaque heap handle | ~9 |
| `EventGroupHandle_t` | opaque heap handle | ~7 |
| `List_t *const`, `ListItem_t *const` | caller-owned struct (init in place) | ~9 |
| `TimeOut_t *const` | caller-owned value struct (init in place) | ~3 |
| `void *` / `void *const` | data buffer (queue/stream payload) | ~22 |
| `StreamBufferCallbackFunction_t`, `TaskFunction_t` | function pointer (callback) | ~10 |
| `StaticQueue_t*`, `StaticTask_t**`, `StackType_t**` | caller-provided static storage | ~9 |

Plus scalars (`size_t`, `TickType_t`, `UBaseType_t`, `BaseType_t`, `uint32_t`, `EventBits_t`) which
need no fixture. **MEASURED:** the failing population is dominated by a *small, closed set* of
FreeRTOS handle families.

---

## Task 2 — Constructor discovery (MEASURED)

Every handle family has create + destroy (and often init/reset) APIs **in the corpus, in the same
translation unit as the CUTs** (they are mostly EXEC_CLEAN functions):

| Type | Create | Init | Reset | Destroy |
|---|---|---|---|---|
| `QueueHandle_t` | `xQueueCreate` / `xQueueGenericCreate` / `xQueueCreateStatic` | `prvInitialiseNewQueue` | `xQueueGenericReset` | `vQueueDelete` |
| `SemaphoreHandle_t` (=Queue) | `xSemaphoreCreateBinary/Mutex/Counting` → `xQueueCreate*` | `prvInitialiseMutex` | — | `vSemaphoreDelete` |
| `TaskHandle_t` | `xTaskCreate` (T\* out-param) / `xTaskCreateStatic` (returns) | `prvInitialiseNewTask` | `vTaskResetState` | `vTaskDelete` / `prvDeleteTCB` |
| `TimerHandle_t` | `xTimerCreate` / `xTimerCreateStatic` | `prvInitialiseNewTimer` | `vTimerResetState` | delete via command |
| `EventGroupHandle_t` | `xEventGroupCreate` / `xEventGroupCreateStatic` | — | — | `vEventGroupDelete` |
| `StreamBufferHandle_t` | `xStreamBufferCreate` / `xStreamBufferGenericCreate` | `prvInitialiseNewStreamBuffer` | `xStreamBufferReset` | `vStreamBufferDelete` |
| `List_t` | — | `vListInitialise` | — | (stack/static) |
| `ListItem_t` | — | `vListInitialiseItem` | — | (stack/static) |
| Heap | (auto on first `pvPortMalloc`) | `prvHeapInit` | `vPortHeapResetState` | `vPortFree` |

**MEASURED:** two constructor shapes exist — *returns the handle* (`xQueueCreate`) and *outputs it
via a `T*` parameter* (`xTaskCreate`). Both are discoverable by return type / out-param + the
`*Create*` / `*Initialise*` naming convention.

---

## Task 3 — Automatic inference potential (MEASURED classification)

Each of the 154 classified by whether it takes an object-handle parameter (constructor-pairing
applies directly) vs no handle (operates on kernel globals):

| Class | Count | % | Inference basis |
|---|---:|---:|---|
| **Object-handle parameter** | **107** | **69%** | constructor pairing (type → in-TU `*Create*`) — **Automatic** |
| **No handle; kernel/global state** | **47** | **31%** | needs module/kernel setup — mixed |

For the 107: the required signal is present in the model — parameter type + a function returning /
out-param'ing that type. **MEASURED** the PoC proves create→executable for this class, and for the
task family the constructor also bootstraps the kernel lists.

For the 47 (HYPOTHESIS, from inspecting the set):
- *Static-create variants* needing caller storage (`StaticQueue_t*`…): declare storage → Automatic (~10).
- *Heap ops* (`vPortFree`, `vPortGetHeapStats`): setup a `pvPortMalloc` / touch heap → Automatic (~5).
- *Scheduler internals* (`vTaskSwitchContext`, `xTaskIncrementTick`, `prvResetNextTaskUnblockTime`):
  need `pxCurrentTCB` + initialised lists → a kernel-bring-up *sequence* (init lists → create task) →
  Suggest / Manual (~25); a few need a live preemptive scheduler → likely Impossible in a host unit
  test (~5).

---

## Task 4 — Sequence discovery (MEASURED + HYPOTHESIS)

**MEASURED:** a complete `create → … → destroy` lifecycle exists for every heap-allocated handle
family (create + `vXxxDelete` pairs above); List/ListItem use `vListInitialise*` with no destroy.
So the canonical unit-test sequence

```
Setup:    <create the object(s)>  [ + optional configure: pre-load state ]
Operate:  <the CUT>
Teardown: <delete the object(s)>   (reverse order)
```

is available for 100% of the 107 handle-param CUTs. **HYPOTHESIS:** the "configure" step (e.g.
pre-loading a queue so a *receive* path is exercised rather than returning empty) is CUT-specific
and NOT needed to make a CUT *executable* — only to make it *cover* a specific path (a Coverage-era
concern, not EM2's "become executable" goal).

---

## Task 5 — What Analysis already knows (MEASURED)

The frozen Analysis `ProgramModel` already contains everything the inference needs as raw data:

| Needed | Present in model? |
|---|---|
| Type of each parameter / global | **Yes** (Symbol→type) |
| Function signatures (params + return type) | **Yes** |
| Call graph | **Yes** (direct_callees, call_sites) |
| Globals + read/write sets | **Yes** (GlobalInfo, reads/writes_globals) |
| References | **Yes** |
| External symbols | **Yes** (External + origin) |
| Storage class | **Yes** (Decl/Symbol) |

**MEASURED — what is MISSING is derived, not raw:**
- A **constructor index** (type → function that returns/out-params it, by name role). Computable
  from the model; not currently exposed.
- **API role tagging** (constructor / destructor / mutator / query for a type). Derivable from name
  convention + signature; not modeled.
- **Precondition extraction** (which parameter a `configASSERT` requires non-NULL / initialised).
  The AST/CFG is present; the *extraction* is not done.
- **Constructor argument inference** (`xQueueCreate` needs `length`, `itemSize`). Beyond the raw
  model — needs defaults/heuristics/user input.

**Conclusion (MEASURED):** Analysis knows enough to build single-object fixtures by constructor
pairing without any Analysis change. EM2 is a *derivation layer on top of the frozen model*.

---

## Task 6 — EM2 architecture (DESIGN ONLY)

A read-only consumer of the Analysis model that populates the EM1 `EnvironmentModel`. No Analysis,
Generation, or Frontend change; it writes only `TestProject.environment`.

```
Analysis ProgramModel (read-only)  +  IObjectFactory registry (EM1 seam)
                          │
                          ▼
        ┌──────────────────── EM2 Inference (new) ────────────────────┐
        │ ObjectResolver      CUT -> required objects (params + read globals) + roles   │
        │ ConstructorResolver type -> {create, init, reset, destroy} from the model     │
        │                     (return-type / out-param + name-role); delegates domain    │
        │                     specifics to IObjectFactory                                │
        │ RelationshipResolver constructor args -> dependent objects/buffers (queue↔data)│
        │ SequencePlanner     order setup (deps first) + teardown (reverse); kernel-init │
        │                     prologue when globals are required                         │
        │ FixtureBuilder      assemble ObjectInstances + Setup/Teardown + Scenario +     │
        │                     Fixture into an EnvironmentModel                            │
        │ InferenceEngine     orchestrates the above per CUT; emits a confidence +       │
        │                     "needs user input" markers where inference is incomplete   │
        └──────────────────────────────────────────────────────────────────────────────┘
                          │
                          ▼
        TestProject.environment  (the EM1 field; consumed by Generation in a LATER milestone)
```

| Component | Inputs | Outputs | Owner |
|---|---|---|---|
| ObjectResolver | CUT signature, reads_globals | required object types + roles | EM2 (new) |
| ConstructorResolver | type, model functions, IObjectFactory | create/init/reset/destroy templates | EM2 + Environment (`IObjectFactory`) |
| RelationshipResolver | constructor arg types | dependent objects + Relationships | EM2 |
| SequencePlanner | resolved objects + deps | ordered Setup/Teardown actions | EM2 |
| FixtureBuilder | all of the above | `EnvironmentModel` (EM1 types) | EM2 |
| InferenceEngine | CUT + model | populated env + confidence/markers | EM2 |

**Integration point:** a new pass **between Strategy and Generation** (or a pre-Generation step),
reading the Analysis model + CUT, writing `TestProject.environment`. It is the producer for the seam
EM1 already wired; Generation becomes its consumer in a later milestone. **No behaviour change until
Generation consumes the field.**

---

## Task 7 — Impact estimation (HYPOTHESIS, from MEASURED inputs)

Grounded in: 107/154 handle-param (MEASURED), constructors exist in-TU for all families (MEASURED),
and the create→executable PoC (MEASURED). The conversion counts are HYPOTHESIS.

| Outcome | Estimate | % of 154 | Confidence |
|---|---:|---:|---|
| **Fully automatic** (constructor pairing; create passes configASSERT → executable) | **~100–115** | ~65–75% | **MEDIUM-HIGH** (PoC-proven mechanism; count varies with multi-object CUTs) |
| **One user click** (choose a create variant / confirm a kernel-init template / supply a size) | ~15–25 | ~10–16% | MEDIUM |
| **Manual fixture** (scheduler-internal state, coordinated multi-object preconditions) | ~15–25 | ~10–16% | MEDIUM |
| **Impossible in a host unit test** (needs a live preemptive scheduler / real threads) | ~5–10 | ~3–6% | LOW-MEDIUM |

**HYPOTHESIS:** solving only the fully-automatic tier makes **~two-thirds of the currently-failing
corpus executable with zero user input**, on top of the 32 already clean — i.e. from 32/186 toward
~130–150/186 executable, before any manual fixtures.

**Note on "executable" vs "meaningful":** MEASURED that create→executable (the PoC returned
`errQUEUE_EMPTY`); making a CUT exercise a *specific* path (a loaded queue) needs the "configure"
step and belongs to Coverage/Oracle, not EM2.

---

## Automation limits (MEASURED / HYPOTHESIS)

- **Constructor arguments** (queue length, item size, task stack depth) have no single correct value
  — MEASURED the types are known; the *values* are not inferable without a default policy or user
  input.
- **Object state ("configure")** is CUT-specific and generally NOT inferable — HYPOTHESIS.
- **Kernel bring-up** for scheduler-internal CUTs requires a sequence and sometimes a running
  scheduler the host sim can't provide unit-style — HYPOTHESIS.
- **Fixture linkage** — MEASURED the constructor closure + application hooks must be linked/stubbed;
  the harness already stubs externals, but a fixture that *calls* real constructors must link them
  real (or the module TU), a build-graph decision for the Generation-consumes milestone.

## User interaction (RECOMMENDATION)

- Default to **fully automatic** for the ~two-thirds; surface a confidence level per CUT.
- For the "one click" tier, present the inferred fixture with the decision to make (which create
  variant, what size) — accept/edit.
- Persist user edits as a first-class `Fixture`/`Scenario` in the EM1 model (already serializable),
  so manual work is reusable and never re-derived.

## Migration plan (RECOMMENDATION)

1. **EM2a — ConstructorResolver + ObjectResolver** (read-only over the model): produce, for each
   handle-param CUT, the inferred create/destroy — *reported only*, no generation. Validate the
   resolver against the MEASURED constructor table.
2. **EM2b — SequencePlanner + FixtureBuilder**: populate `TestProject.environment` for the
   fully-automatic tier. Still no Generation change.
3. **EM3 (separate) — Generation consumes `environment`**: emit setup/CUT/teardown; re-run the
   execution sweep and measure the executable-count delta against this ADR's estimate.
4. Kernel-init templates and the one-click tier follow.

## Risks (HYPOTHESIS)

- **Over-confident automation** producing a fixture that compiles but mis-tests (wrong size/state) —
  mitigate with confidence levels + "executable ≠ verified" separation (Oracle stays deferred).
- **Constructor-argument defaults** encoding hidden assumptions — mitigate by making them explicit,
  editable, and persisted.
- **Fixture linkage blow-up** (pulling whole modules) inflating build time — MEASURED the PoC linked
  ~8 TUs; quantify in EM3.
- **Domain leakage** into the generic core — mitigate by keeping all FreeRTOS knowledge behind
  `IObjectFactory` (EM1 seam), never in ObjectResolver/SequencePlanner.

## Validation strategy (RECOMMENDATION)

- Resolver unit tests against the MEASURED constructor table (type → expected create/destroy).
- A golden set of ~10 hand-verified fixtures (like the PoC) as regression anchors.
- The decisive metric at EM3: re-run the 186 execution sweep with fixtures on and measure the
  executable-count delta vs the HYPOTHESIS here — turning these estimates into MEASURED numbers.

---

**Bottom line (RECOMMENDATION):** the program model already contains what is needed to infer
single-object fixtures; constructor pairing is deterministic and PoC-proven; ~two-thirds of the
failing corpus is a realistic fully-automatic target. Proceed to EM2a (ConstructorResolver /
ObjectResolver, report-only) as the next implementation milestone — no Analysis/Frontend/Generation
change, read-only over the frozen model, writing only the EM1 environment field.
