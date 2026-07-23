# ADR-024 — KnowledgeExtractor (EK1)

**Status:** IMPLEMENTED (report-only). Replaces curated knowledge population with automatic
extraction from the program's signatures + typedefs (ADR-023). The `ConstructorResolver` and its
tests are unchanged; no generation/execution/behaviour change; no commits. Tags: **MEASURED**,
**HYPOTHESIS**, **RECOMMENDATION**.

Production architecture becomes:

```
Analysis (frozen) ──> KnowledgeExtractor ──> ConstructorIndex ──> ConstructorResolver (unchanged)
                          ▲
                          └── optional minimal hints (family label + preferred variant)
```

---

## Architecture

`KnowledgeExtractor::extract(SignatureInventory, KnowledgeHints) -> ConstructorIndex`.

- **Input** — a `SignatureInventory`: functions (`name`, `return_type`, `param_types`) and typedefs
  (`alias -> underlying`), i.e. a projection of the frozen Analysis model produced by a thin driver.
  The extractor takes strings, so the Environment module stays a leaf (no Analysis dependency).
- **Output** — the SAME `ConstructorIndex` (EM2a). Consumers cannot tell curated from extracted.
- **Hints** — optional and minimal; empty is valid.

---

## Extraction rules (MEASURED to fire on the corpus)

1. **Constructor by return type (structural, no names):** a function whose return type resolves to a
   pointer-to-struct-tag is a constructor for that tag. (`QueueHandle_t xQueueGenericCreate(...)` →
   constructor for `QueueDefinition`.)
2. **Out-parameter constructor:** a scalar-returning function with a `T**` parameter (pointer to a
   handle) is a constructor. (`BaseType_t xTaskCreate(..., TaskHandle_t*)`.)
3. **Initializer (caller-owned objects):** a `void` function taking a single `T*` whose name carries
   an init convention initialises the object in place. (`vListInitialise(List_t*)`.) Used as the
   construction step when no return/out-param constructor exists.
4. **Destructor / Reset:** the function taking the object whose name matches the role convention
   (`Delete`/`Free`/`Destroy`, `Reset`). Structural free/write analysis is not in the signature
   projection, so the name is the available signal — used only where structure is unavailable
   (per the milestone rule).
5. **Operations:** other functions taking the object.
6. **Buildable-only registration:** a tag is registered ONLY if it has a constructor or an
   initializer. A type seen only as an operation parameter stays **Unknown** — recognised but not
   constructible; never guessed.
7. **Primary-variant selection (keeps Ambiguous = 0):** among several constructors for a tag, prefer
   dynamic (no `Static*` parameter), then fewest parameters, then deterministic (name). A hint may
   override. One is always chosen, so the index stays 1:1 and the resolver never sees ambiguity.

---

## Alias resolution (the EM2b "Unknown" fix)

Types are canonicalised to their underlying **struct tag** by following the typedef chain
(`resolve_tag`), unifying the public handle and the internal struct:

```
QueueHandle_t ─typedef→ struct QueueDefinition *          ┐
Queue_t ─typedef→ xQUEUE ─typedef→ struct QueueDefinition ┴─→ tag "QueueDefinition"
```

MEASURED alias chains in the corpus: `Queue_t→xQUEUE→QueueDefinition`,
`TCB_t→tskTCB→tskTaskControlBlock`, `Timer_t→xTIMER→tmrTimerControl`,
`StreamBuffer_t→StreamBufferDef_t`, `EventGroup_t→EventGroupDef_t`, `List_t→xLIST`,
`ListItem_t→xLIST_ITEM`. The constructor knowledge is registered under **every alias** of the tag, so
a `Queue_t *` parameter — previously **Unknown** in EM2b — now resolves to the same constructor as
`QueueHandle_t`. This is derived purely from typedef information already in the frozen model.

---

## Derived vs hinted knowledge

| Knowledge | Source |
|---|---|
| Constructor (return / out-param) | **Derived** (structural) |
| Initializer / Destructor / Reset | **Derived** (name convention where structure is unavailable) |
| Operations | **Derived** |
| Alias unification | **Derived** (typedefs) |
| **Object family label** (`Queue`, `Task`, …) | **Hint** (not a structural fact) |
| **Preferred constructor variant** (semantic default) | **Hint** (structural default is deterministic but not always semantic) |
| Argument semantics | Neither yet (future) |

The hint provider (`freertos_hints()`) is **7 family labels + 1 preferred variant** — it enumerates
**no** constructors. `KnowledgeHints{}` (empty) is valid; the extractor works with zero hints
(constructors resolve; only family labels are then `Unknown`).

---

## Migration from the curated provider

- `make_freertos_constructor_index()` is **no longer the production populator**. It is retained as a
  bootstrap/fallback and as the fixture for the pre-EK1 EM2a/EM2b tests (which remain unchanged and
  green, per the milestone rule).
- The production path is **KnowledgeExtractor + minimal hints**. It works on any C codebase (no
  FreeRTOS names in the extractor) and — because it reads typedefs — resolves aliases the hand-list
  missed.

---

## Measured before / after (same resolver, same 154-CUT corpus)

| Metric | Curated (EM2b baseline) | **Extracted (EK1)** |
|---|---:|---:|
| Objects examined | 211 | 211 |
| **Resolved** | 90 | **126** |
| **Unknown** | 41 | **5** |
| Unsupported (buffers/callbacks) | 80 | 80 |
| **Ambiguous** | 0 | **0** |
| CUTs fully resolved | 64 | 79 |

*(MEASURED via the compiled extractor + unchanged resolver over the corpus; the env-gated test prints
`EK1_EXTRACTED` alongside the `EK1_BASELINE`.)*

**Goal met:** Unknown reduced 41 → 5 while Ambiguous stayed 0 and resolved rose 90 → 126 — using
derived knowledge, not a hand list. Unsupported is unchanged (data buffers/callbacks are a different
resolver's job, out of EK1 scope).

---

## Remaining limitations

1. **~5 residual Unknown (MEASURED):** objects whose initialiser does not match a name convention
   (e.g. `TimeOut_t` via `vTaskSetTimeOutState`) — a write-analysis signal (not in the signature
   projection) would catch them. **Can defer.**
2. **Signature projection (HYPOTHESIS):** EK1's inventory is projected from the corpus source (the
   API surface the analysis parses). Wiring the extractor to the LIVE model via an ABI/model dump is
   a follow-up; the extractor logic is unchanged by the source.
3. **Naming fallback for destructor/init/reset:** structural (free/write) analysis would remove the
   naming dependence. **Should fix** when the projection carries call-graph/write facts.
4. **80 Unsupported unchanged:** data buffers + callbacks need a BufferResolver/StubResolver sibling
   (EM2c), not a constructor. **Out of scope.**
5. **Family / preferred-variant remain hints** by nature. **By design.**

---

## Recommendation

**RECOMMENDATION:** adopt KnowledgeExtractor as the production populator (option 4 of ADR-023 —
hybrid). Next milestones: (a) wire the extractor to the live model via a small read-only projection
from Analysis; (b) EM2c FixtureBuilder consuming the resolved objects + a buffer/stub resolver; (c)
optionally add write/call-graph facts to the projection to remove the naming fallback and the ~5
residual Unknown. The curated provider is now minimal and optional, exactly as ADR-023 concluded.

**EK1 is complete: runtime knowledge is derived automatically from the model, aliases are resolved,
Unknown fell 41 → 5 with 0 ambiguity, and the resolver is unchanged. Stop.**
