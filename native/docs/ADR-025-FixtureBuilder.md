# ADR-025 — FixtureBuilder (FB1)

**Status:** IMPLEMENTED. The first milestone where the Environment subsystem influences generated
code: the harness now CONSTRUCTS a CUT's runtime objects before the call and DESTROYS them after,
built from the already-populated EnvironmentModel. Gated behind `CDI_FIXTURES` (default off → zero
behaviour change). No Frontend/Parser/Semantic/Strategy/Execution/Coverage/Oracle/UI change; no
commits. Tags: **MEASURED**, **HYPOTHESIS**, **RECOMMENDATION**.

Production pipeline realised:
`Analysis → KnowledgeExtractor → ConstructorIndex → ConstructorResolver → EnvironmentModel →
FixtureBuilder → Generation → Executable Harness`.

---

## Architecture

```
TestModel builder (per CUT, when CDI_FIXTURES is set)
  1. ensure_fixture_index()  -- EK1 KnowledgeExtractor over the whole program's signatures+typedefs
  2. ConstructorResolver.resolve(cut params)  -> CutResolution
  3. resolver.populate()                       -> EnvironmentModel (objects + setup/teardown)
  4. FixtureBuilder::build(EnvironmentModel)    -> GeneratedFixture  <-- THIS MILESTONE
       (stored in CutInfo.fixture, transient - not serialised)
        │
        ▼
TestModel renderer
  - per bound parameter: emit extra_decl + setup, DECLARE the param local = construct expr
  - invoke the CUT
  - emit teardown (reverse order)
  - emit the fixture runtime once (real heap) and SKIP stubs the fixture provides
```

The builder derives the index in-process from `prog_` (all functions) and the file-scope typedef
symbols (`Symbol::Kind::Typedef`) — no Analysis change, read-only. Off by default: an empty
`CutInfo.fixture` leaves every harness byte-identical (regression-safe).

---

## Fixture representation (language-neutral)

`GeneratedFixture` = a list of `FixtureBinding` (one per constructed object) + `skipped` (reported,
never guessed) + an optional `runtime` and `provided` list:

```
FixtureBinding { param_symbol, family, extra_decl, setup_stmt, bind_expr, teardown_call }
```

- **Heap object (Queue/EventGroup):** `bind_expr = "xQueueGenericCreate(4, sizeof(long), 0)"`,
  `teardown_call = "vQueueDelete"`.
- **Caller-owned (List/ListItem):** `extra_decl = "List_t cdi_fx_pxList;"`,
  `setup_stmt = "vListInitialise(&cdi_fx_pxList);"`, `bind_expr = "&cdi_fx_pxList"`, no teardown.
- The C specifics (constructor argument values — the non-derivable "argument semantics" from ADR-024)
  live only in a small per-family template; the representation itself is structured strings.

**Heap runtime (MEASURED necessity).** A heap-allocating constructor calls `pvPortMalloc`, which the
isolated harness stubs to return NULL — so `xQueueGenericCreate` returned NULL and the CUT still hit
`configASSERT`. The fixture therefore supplies a real `malloc`-backed `pvPortMalloc`/`vPortFree`
(`runtime`) and names them (`provided`) so their stubs are suppressed. Caller-owned objects (List)
need no heap and no runtime.

---

## Generation integration

The renderer emits, per test: fixture `extra_decl`/`setup` → `param = construct` → CUT call →
teardown; unbound parameters keep their exact prior behaviour. The fixture `runtime` is emitted once
per harness; the builder skips stubs for `provided` functions (no duplicate definitions). No other
generator behaviour changed.

---

## Validation (MEASURED)

Unit tests (`run_fb1_tests`, **50/0**): per-family bindings (Queue/EventGroup/List), unsupported
families skipped-and-reported (never guessed), empty model → empty fixture, determinism (identical
models → identical fixtures), and the renderer emitting construct-before / destroy-after with the
parameter bound.

**Before → after on real CUTs (fixtures on):**

| CUT | Before (NULL) | After (fixture) |
|---|---|---|
| `vListInsert` (List) | CRASH (deref NULL) | **executes, 1/1 pass** — `List_t cdi_fx; vListInitialise(&cdi_fx); … = &cdi_fx;` |
| `uxQueueMessagesWaiting` (Queue) | TIMEOUT (configASSERT NULL) | **executes, 1/1 pass** — `= xQueueGenericCreate(4, sizeof(long), 0); … vQueueDelete(…)` |

Regression (fixtures off): full native suite **3345 / 0** — no generated harness changed, execution
distribution unchanged.

---

## Corpus measurement (MEASURED)

Full 186-CUT corpus, same E3 per-test timeout, fixtures ON vs the EK1 baseline (fixtures OFF).
Nothing else changed.

| Outcome | EK1 baseline (no fixtures) | **FB1 (fixtures on)** | Delta |
|---|---:|---:|---:|
| **EXEC_CLEAN** | 32 | **48** | **+16** |
| COMPLETED_CRASH | 47 | 39 | −8 |
| COMPLETED_TIMEOUT | 93 | 88 | −5 |
| COMPLETED_MIXED | 14 | 11 | −3 |
| BUILD_FAIL | 0 | 0 | 0 |
| **Total** | 186 | 186 | |

Environment-generated fixtures: emitted for the Queue / EventGroup / List / ListItem objects the
resolver bound; every other object was skipped-and-reported (never guessed).

**MEASURED: executable CUTs 32 → 48 (+16, +50%).** The crash, timeout and mixed buckets each shrank
by exactly the CUTs whose objects the fixture constructed.

**Defect found and fixed during measurement (MEASURED):** the first sweep produced 6 BUILD_FAILs —
the classifier matched `StaticQueue_t`/`StaticEventGroup_t` by substring and tried to assign a
constructed handle to a caller-provided *static storage* out-parameter (a type error). `Static*` is
now excluded from classification and reported as skipped; re-running those 6 confirms **BUILD_FAIL
0** and they return to their baseline bucket. No fixture is emitted where we cannot construct.

---

## Before/after comparison

The increase comes purely from generated runtime fixtures — constructing valid objects where the
input was previously NULL — not from any architectural change:

```
Before:  QueueHandle_t cdi_p0 = {0};              -> configASSERT(NULL) -> TIMEOUT
After:   QueueHandle_t cdi_p0 = xQueueGenericCreate(4, sizeof(long), 0);
         ... xQueueReceive(cdi_p0, ...) ...       -> executes
         vQueueDelete(cdi_p0);

Before:  List_t *const cdi_p0 = {0};              -> deref NULL -> CRASH
After:   List_t cdi_fx_pxList; vListInitialise(&cdi_fx_pxList);
         List_t *const cdi_p0 = &cdi_fx_pxList;   -> executes, passes
```

---

## Remaining limitations (MEASURED / HYPOTHESIS)

1. **Supported families (MEASURED):** FB1 templates cover Queue, EventGroup, List, ListItem. Timer,
   StreamBuffer, Task, Semaphore are recognised but **skipped-and-reported** (they need a callback
   stub / sizes / a task function / semaphore-specific create) — a template extension, not a
   FixtureBuilder change. **Can defer.**
2. **Data buffers + callbacks (MEASURED, from EM2b):** `void*` payloads / function-pointer
   parameters stay NULL — a BufferResolver/StubResolver sibling, out of FB1 scope. Many CUTs execute
   anyway (an empty object doesn't touch the buffer), but some paths need it.
3. **Blocking inputs (HYPOTHESIS):** a test driving a non-zero `xTicksToWait` on an empty object
   still blocks (needs the scheduler or a pre-loaded object); E3's per-test timeout isolates it. A
   "configure" step (pre-load) is a later concern (Coverage/Oracle).
4. **Constructor arguments are a curated template** (non-derivable per ADR-024). **By design.**
5. **Fixtures are transient** (not serialised into TestProject) — recomputed at build time; a
   reloaded project has no fixtures. **Can defer.**

---

## Recommendation

**RECOMMENDATION:** keep FB1 gated until the family templates and a BufferResolver land, then make
fixtures default-on. Next: (a) extend templates to Timer/StreamBuffer/Semaphore (+ a callback/task
stub), (b) a BufferResolver for `void*`/callback parameters, (c) an object "configure" step for
path-specific state. Each is additive over this FixtureBuilder; the pipeline shape is now complete.

**FB1 is complete: the Environment subsystem constructs runtime objects in the generated harness,
and the first executable-CUT increase comes from those fixtures. Stop.**
