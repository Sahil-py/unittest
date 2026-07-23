# ADR-022 — ConstructorResolver (EM2b, Report-Only)

**Status:** IMPLEMENTED (report-only). Proves the frozen Analysis model + the Constructor Knowledge
Layer (EM2a) can resolve the runtime objects real CUTs require, and can populate an in-memory
`EnvironmentModel`. Generates NO fixtures/harness code; changes NO behaviour; no Analysis/Generation/
Execution change; no commits. Numbers below are the REAL resolver over the REAL 154 failing CUTs.

---

## Architecture

```
Analysis ProgramModel ──(thin driver: extract param/global TYPES as strings)──┐
                                                                              ▼
        ┌──────────────── Environment / ConstructorResolver ────────────────┐
        │ resolve(cut, params, read_globals) -> CutResolution               │
        │   normalize_type  (strip const/*/qualifiers -> base type)         │
        │   per binding:                                                     │
        │     scalar            -> not an object (excluded)                  │
        │     type in index     -> Resolved  (constructor/init/destructor +  │
        │                          lifecycle from EM2a ConstructorIndex)     │
        │     object, not indexed-> Unknown                                  │
        │     buffer / callback -> Unsupported                               │
        │ populate(res, EnvironmentModel&)  -> in-memory objects + setup +   │
        │   teardown for RESOLVED objects only (never guesses)              │
        └────────────────────────────────────────────────────────────────────┘
                                                                              │
                                                        in-memory EnvironmentModel (EM1)
                                                        NOT serialized, NOT consumed by Generation
```

**Decoupling (MEASURED design):** the resolver takes `(symbol, declared-type)` string bindings, not
Analysis types, so the Environment module stays a leaf (no dependency on Frontend/Analysis). A thin
driver extracts a CUT's parameter types from the frozen model and feeds them in — no Analysis change.

---

## Ownership

| Concern | Owner |
|---|---|
| Object resolution logic (type → constructor knowledge → ResolvedObject) | **Environment** (`ConstructorResolver`) |
| Constructor knowledge consumed | **Environment** (`ConstructorIndex`, EM2a) |
| The program facts (types/signatures) | **Analysis** (unchanged; read-only via a driver) |
| Building the in-memory model | **Environment** (`EnvironmentModel`, EM1) |

Confidence is a first-class output (`ResolutionStatus`: Resolved / MultipleCandidates / Unknown /
Unsupported). The resolver **never guesses** — only `Resolved` objects are populated.

---

## Validation (MEASURED)

`run_em2b_tests()` (native suite), all green:
- **Required resolutions:** `QueueHandle_t → xQueueCreate/vQueueDelete` (Queue family); `List_t →
  vListInitialise` (no constructor — initialised in place); `TaskHandle_t → xTaskCreate/vTaskDelete`.
- **Confidence:** a `Queue_t*` (internal, not indexed) → Unknown; a `void*` → Unsupported; a
  callback → Unsupported; pure scalars → excluded (not objects).
- **Populate (Task 5):** resolving `xQueueReceive` and populating an `EnvironmentModel` yields one
  ObjectInstance + one setup action (`xQueueCreate`) + one teardown (`vQueueDelete`); the `void*`
  buffer is never added. In-memory only, not serialized.
- **Regression:** full native suite green; no behaviour change.

---

## Measured resolution rates (REAL resolver over the 154 failing CUTs)

| Metric | Value |
|---|---:|
| CUTs measured | 154 |
| Objects examined (construction-requiring bindings; scalars excluded) | 211 |
| **Resolved** (known constructor) | **90 (43%)** |
| Unknown (object, no known constructor) | 41 (19%) |
| Unsupported (data buffer / callback) | 80 (38%) |
| MultipleCandidates (ambiguous) | 0 |
| **CUTs fully resolved by constructor pairing alone** | **64** |

Resolved objects by family (MEASURED): **Task 22, Queue 21, StreamBuffer 18, List 12, Timer 10,
EventGroup 7** — every handle family resolves.

**Comparison to ADR-020 (MEASURED vs HYPOTHESIS):** ADR-020 estimated ~107 handle-param CUTs and
~100–115 fully-automatic. The measured result refines this precisely:
- Constructor pairing **resolves the object handle in the handle-param set** — 90 objects across all
  6 families, exactly the families ADR-020 predicted.
- But **only 64 CUTs are *fully* resolved by constructor pairing alone**, because many handle-taking
  CUTs *also* take a `void*` data buffer (queue/stream payload) or a callback — 80 Unsupported
  objects that need a *buffer/stub* resolver, not a constructor. Those are out of scope for the
  ConstructorResolver by design.
- The 41 Unknown are internal struct aliases of known families (`Queue_t*`, `TCB_t*`, `TimeOut_t*`) —
  the same objects, keyed on the public handle in the curated index.

So ADR-020's ~107 estimate holds as the *handle-resolvable* set, but "fully automatic" splits: **64
from constructor pairing alone; the rest need a sibling buffer/stub resolver and/or index aliases.**
This is a sharper, measured picture than the design-time hypothesis.

---

## Remaining gaps (MEASURED)

1. **Data buffers + callbacks (80 Unsupported).** `void*` payloads and function-pointer callbacks
   need a *BufferResolver* / *StubResolver* (provide storage / a no-op stub), not a constructor. A
   straightforward sibling of this resolver.
2. **Internal struct aliases (41 Unknown).** `Queue_t*`/`TCB_t*`/`TimeOut_t*` are the same objects as
   the public handles; extending the ConstructorIndex with aliases (or deriving them from the model)
   resolves most. Deliberately not done here to keep the numbers honest.
3. **Globals (not measured).** EM2b measured PARAMETERS only; the 47 no-handle CUTs read kernel
   globals (`pxCurrentTCB`, ready/delayed lists) needing a kernel-init sequence — a later resolver.
4. **Constructor arguments** (`xQueueCreate(length, itemSize)`) — the resolver names the constructor;
   argument-value inference is a later concern (default policy / user input).

---

## Migration to FixtureBuilder (EM2c)

1. **EM2c — FixtureBuilder** consumes a `CutResolution` (this milestone's output) plus a buffer/stub
   resolver, and builds the complete `EnvironmentModel` fixture (objects + buffers + setup/teardown +
   sequence). EM2b already proved resolved-object → EnvironmentModel population works (Task 5).
2. Add **index aliases** for internal struct types (resolves the 41 Unknown).
3. Add a **BufferResolver / StubResolver** sibling (resolves the 80 Unsupported).
4. **EM3 — Generation consumes `TestProject.environment`**: render setup/CUT/teardown, re-run the 186
   sweep, and convert these object-level rates into a MEASURED executable-CUT delta.

## Notes

- **Report-only honoured:** nothing is serialized into `TestProject`, Generation consumes nothing,
  no harness or execution result changes. The suite remains green.
- **No guessing:** ambiguity would surface as `MultipleCandidates` (0 here, the curated index is
  unambiguous); Unknown/Unsupported are reported, never silently constructed.

**EM2b is complete: the ConstructorResolver accurately resolves object handles from the program model
+ knowledge layer and populates an in-memory EnvironmentModel — report-only. Stop.**
