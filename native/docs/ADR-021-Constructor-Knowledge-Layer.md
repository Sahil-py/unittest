# ADR-021 — Constructor Knowledge Layer (EM2a)

**Status:** IMPLEMENTED (infrastructure). A read-only knowledge layer only — no fixture generation,
no Analysis/Generation/Execution change, no `EnvironmentModel` change, no commits. Delivers the
derived knowledge ADR-020 identified as missing (constructor index, API roles, object families,
lifecycle) as reusable infrastructure.

---

## Architecture

A new layer inside the Environment subsystem, sitting *beside* the EM1 model. It is domain-agnostic
at the core; the one FreeRTOS mapping is isolated behind a provider.

```
        ┌──────────────────── Environment subsystem ────────────────────┐
        │  constructor_index.h/.cpp   (GENERIC, domain-free)             │
        │    ApiRole      { Constructor, Destructor, Initializer, Reset, │
        │                   Operation, Configuration, Unknown }          │
        │    ObjectFamily { Queue, Task, Timer, Semaphore, List,         │
        │                   StreamBuffer, EventGroup, Unknown }          │
        │    ConstructorInfo  (create/init/reset/destroy + ops/configs)  │
        │    Lifecycle        (ordered construct→operate→destroy stages) │
        │    ConstructorIndex (register + lookup by type / by any role)  │
        │                                                                │
        │  object_factory.h   IObjectFactory  (EXTENDED, Task 5):        │
        │    supported_object_types() / constructor_info() / lifecycle() │
        │                                                                │
        │  freertos_knowledge.h/.cpp  (CURATED domain provider):         │
        │    make_freertos_constructor_index()                           │
        │    FreeRtosObjectFactory : IObjectFactory  (read-only;         │
        │        create() returns "" — NO generation in EM2a)            │
        └────────────────────────────────────────────────────────────────┘
```

The generic core knows nothing about FreeRTOS. All FreeRTOS API names live in one curated file
(`freertos_knowledge.cpp`), every entry measured to exist in the corpus (ADR-020, Task 2). No
FreeRTOS knowledge entered Analysis or the parser.

---

## Ownership

| Concern | Owner |
|---|---|
| Generic knowledge representation (index, roles, families, lifecycle) | **Environment** (`constructor_index`) |
| Read-only knowledge exposure via the factory seam | **Environment** (`IObjectFactory`, extended) |
| FreeRTOS constructor mapping (curated) | **Environment** (`freertos_knowledge`, isolated provider) |
| The program facts the knowledge describes (types, signatures, call graph) | **Analysis** (unchanged; read-only consumer relationship, not used yet in EM2a) |

`ConstructorIndex` is populated by explicit `register_type()` calls — **no inference** (per Task 1).
A later milestone may *derive* or augment the index from the Analysis model; the layer's shape does
not change.

---

## Interfaces

- **`ConstructorIndex`** — `register_type()`; `by_object_type()`, `by_constructor()`,
  `by_destructor()`, `by_initializer()`, `by_reset()`; `role_of(fn)` → `ApiRole`; `lifecycle(type)`
  → ordered `Lifecycle`; `object_types()`, `size()`.
- **`ConstructorInfo`** — `object_type`, `family`, `constructor`, `initializer`, `reset`,
  `destructor`, `operations`, `configurations`, with `has_constructor/destructor/initializer`.
- **`IObjectFactory` (extended)** — added `supported_object_types()`, `constructor_info(type)`,
  `lifecycle(type)`; `create()` remains and returns "" in EM2a (no generation).
- **`FreeRtosObjectFactory`** — the curated read-only provider.

---

## Validation (MEASURED)

`run_em2a_tests()` (native suite), all green:

- **Required lookups:** `QueueHandle_t → xQueueCreate / vQueueDelete`; `List_t → vListInitialise`
  (no constructor/destructor — caller-owned storage); `TaskHandle_t → xTaskCreate / vTaskDelete`.
- **Reverse lookups:** by constructor / destructor / initializer / reset each resolve the type;
  unknown names return null.
- **API roles:** `role_of` classifies constructor / destructor / initializer / reset / operation /
  configuration / unknown.
- **Lifecycle:** `QueueHandle_t` → 3 ordered stages (Constructor → Operation(the CUT) → Destructor);
  `List_t` → 2 (Initializer → Operation); unknown → empty.
- **Factory + no generation:** `IObjectFactory` exposes types/info/lifecycle; `create()` returns ""
  and leaves the `EnvironmentModel` untouched.
- **Regression:** full native suite green; no behaviour change anywhere.

---

## Future consumers

The layer is deliberately independent so every future capability reuses it:

- **Environment Modeling (EM2 ConstructorResolver)** — the primary consumer: resolve a CUT's object
  types to their constructors/destructors to plan fixtures.
- **Generation** — later, emit setup/teardown from the resolved lifecycle.
- **UI** — present the inferred constructor/lifecycle and let a user pick a `create` variant.
- **Oracle** — know which functions are constructors vs operations when reasoning about state.
- **Future AI assistance** — a structured, queryable knowledge base rather than ad-hoc name matching.

---

## Migration plan

1. **EM2a (this ADR)** — the knowledge layer + curated FreeRTOS provider, read-only. DONE.
2. **EM2b — ConstructorResolver** — consume the Analysis model + this index to resolve, per failing
   CUT, its required objects and their create/destroy (report-only; no generation). May *derive*
   index entries from the model (function return type / out-param + name role) to reduce curation.
3. **EM2c — SequencePlanner / FixtureBuilder** — populate `TestProject.environment` for the
   fully-automatic tier (ADR-020 estimate ~100–115 CUTs). Still no Generation change.
4. **EM3 — Generation consumes `environment`** — emit setup/CUT/teardown; re-run the 186 sweep and
   convert ADR-020's HYPOTHESIS into MEASURED executable-count numbers.

## Notes

- **No inference in EM2a** — the curated provider is explicit knowledge. Deriving the index from the
  program model is EM2b, kept separate so the representation is validated before the derivation.
- **Domain isolation** — all FreeRTOS specifics are in one file behind `IObjectFactory`; AUTOSAR /
  POSIX / bare-metal providers are peers, added without touching the generic layer or Analysis.

**EM2a is complete: the Constructor Knowledge Layer exists as reusable, read-only infrastructure,
exposed through the factory seam, generating nothing. Stop.**
