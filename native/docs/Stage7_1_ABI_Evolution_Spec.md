# Stage 7.1 — ABI Evolution Specification

Design of the next-generation CanDoIt ABI surface, resolving the blockers in the Stage 7 audit.

**Design only.** Declarations below are **specification notation**, not implementation — an ABI spec is not
expressible without naming functions and structures. No bodies, no C#, no P/Invoke.

**Verdict: GO.** Zero breaking changes. Two additive MINOR bumps: **1.9 → 1.10 (0a)** and **1.10 → 1.11 (0b)**.

---

## 0. The governing finding — the ABI already declares the right doctrine

`candoit_abi.h` states, verbatim:

> **RULE: Handles are for LIFETIMES. Buffers are for DATA. EntityId is for IDENTITY.**
>
> There will NEVER be a `cdi_function`, `cdi_type` or `cdi_symbol` handle… A per-entity handle invites
> `GetName(h)`, `GetParamCount(h)`, `GetParam(h,i)`… On a 100k-function project that is millions of
> managed↔native transitions. **We would have built a native engine and then throttled it through a straw.**
>
> **Bulk model data will cross ONCE, as a flat buffer.**

**The test-model read API violates this doctrine.** `cdi_project_get_test_input(project, cut, test_index,
input_index, …)` is precisely the `GetParam(h, i)` shape the header bans — one transition per input, per
stub, per requirement. On the production corpus (16,606 tests) that is ~100k transitions to populate a
project.

**This specification therefore does not introduce a new philosophy. It returns the test model to the ABI's
own stated one.** That reframing matters: the flat-buffer design below is not my preference, it is the
existing contract applied where it was not.

Four constraints inherited and honoured throughout:

| Rule | Applied as |
|---|---|
| Size-prefixed structs, append forever | Every new struct opens with `uint32_t size` |
| No pointers inside returned buffers — `uint32_t` offsets | All variable-length data is offset-addressed |
| Fixed-width types only | No `bool`, `long`, `size_t` anywhere |
| Opaque handles only, for lifetimes | No new handle types except one run session (§7) |
| MINOR = additive forever; MAJOR = never | New capability arrives as **new `kind` values on existing entry points** |

---

## 1. ABI capability matrix

| Capability | Engine | ABI today | UI needs | Status |
|---|---|---|---|---|
| Project open/create/analyze | ✅ | ✅ | ✅ | **Supported** |
| Function / global / type / callee metadata | ✅ | ✅ | ✅ | **Supported** |
| Test plan (args, recommended values, source) | ✅ | ✅ | ✅ | **Supported** |
| Test case read — name, cut, category, oracle, justification | ✅ | ✅ | ✅ | **Supported** |
| Test inputs read (incl. globals) | ✅ | ✅ (chatty) | ✅ | **Partial** — doctrine violation |
| Expected return / expected globals read | ✅ | ✅ | ✅ | **Partial** — chatty |
| Requirements read | ✅ | ✅ | ✅ | **Partial** — chatty |
| Generated harness read | ✅ | ✅ | ✅ | **Supported** |
| **Stub: single return, expect-called** | ✅ | ✅ | ✅ | **Supported** |
| **Stub: return sequence** | ✅ M5 | ❌ | ✅ | **Not supported** |
| **Stub: argument rules** | ✅ M5 | ❌ | ✅ | **Not supported** |
| **Stub: min/max call bounds** | ✅ M5 | ❌ | ✅ | **Not supported** |
| **Cross-stub call order** | ✅ M5 | ❌ | ✅ | **Not supported** |
| **Create / update / delete / clone / rename test** | ✅ model | ❌ | ✅ | **Not supported** |
| **Persist edited test project** | ✅ | ⚠️ `save_tests` only saves engine-generated state | ✅ | **Not supported** |
| Build harness | ✅ BuildApi | ❌ | ✅ | **Not supported** |
| Execute tests / per-test dispatch | ✅ BuildApi | ❌ | ✅ | **Not supported** |
| Progress reporting | ✅ | ❌ | ✅ | **Not supported** |
| Cancellation | ✅ core | ❌ | ✅ | **Not supported** |
| Run results | ✅ | ❌ | ✅ | **Not supported** |
| History / statistics | ✅ History | ❌ | ✅ | **Not supported** |
| Change-based selection | ✅ Cbt | ❌ | ✅ | **Not supported** |
| Multi-environment orchestration | ✅ Coordinator | ❌ | ✅ | **Not supported** |
| Coverage | ✅ M13 | ❌ | deferred | **Not supported** (not required for V1) |

**Score: 8 supported, 4 partial, 13 not supported.** Every "not supported" row is engine capability that
exists and is tested.

---

## 2. Missing export report — why each blocks WPF

| # | Missing | Blocks |
|---|---|---|
| E1 | Any mutation entry point | The Test Editor cannot save. The product's primary workspace is read-only. **Total blocker for Phase 4.** |
| E2 | Rich-stub read fields | Stage 5.3's stub editor cannot display sequences, argument rules or call bounds — it cannot render the data it exists to edit. |
| E3 | `expected_call_order` | The Call Order section has no data source. |
| E4 | Test-project persistence for *edited* state | Even with mutation, edits could not survive a session. |
| E5 | Build/run entry points | No Run, Results, or Run Progress. |
| E6 | Progress callback contract | Long operations appear as hangs. |
| E7 | Cancellation | Uncancellable analysis/build/run; violates "UI never blocks". |
| E8 | History access | No History panel, no trends, no statistics. |
| E9 | CBT selection | No "Run Impacted". |
| E10 | Capability discovery | The UI must *assume* what the engine supports instead of asking — the exact failure that produced two blind spots. |
| E11 | Variable-length string transport | 96-byte fields silently truncate; a symmetric write API would turn that into data loss. |

---

## 3. Serialization boundary — **No. Managed code must never read project JSON.**

Five independent reasons, any one sufficient:

1. **Two writers, one truth.** The C++ `serialization.cpp` and a managed reader would both encode schema knowledge and would drift the first time either changed.
2. **Migration would be bypassed.** The engine owns v1→v2 migration. A managed reader loading a v1 document would silently mis-handle it.
3. **Determinism discipline lives in native.** Byte-identity gates (M5/M6) are enforced on the native rendering path. A managed writer sits outside every one of them.
4. **Version coordination becomes quadratic.** JSON schema version × ABI version, independently evolving.
5. **It is irreversible in practice.** Once managed code parses the format, every future format change is a two-repo change forever. This is the debt item Stage 7 rated *near-certain* if 0a is late.

**This specification's success criterion is that no reason to open the JSON remains.** §4 (read snapshot) and
§5 (edit batch) together cover the full model surface, which is what removes the temptation rather than
merely forbidding it.

---

## 4. Read path — one buffer per unit, offset-addressed

Replaces ~N per-element calls with **one call per unit**. The two-call size query is the established pattern
for unknown-length data.

```c
/* Snapshot every test for one CUT into a single flat buffer.
   Call once with buffer=NULL to learn required_len, then once to fill.
   Returns CDI_STATUS_BUFFER_TOO_SMALL if buffer_len < required. */
CDI_API cdi_status CDI_CALL cdi_project_read_tests(
        cdi_project project, const char* cut_name,
        void* buffer, uint32_t buffer_len,
        uint32_t* out_required_len);
```

**Buffer layout** — a header, typed records, and a string pool. All references are `uint32_t` byte offsets
from the buffer base, never pointers, so the buffer is copyable, cacheable and deterministic.

```c
typedef struct cdi_test_snapshot_header {
    uint32_t size;               /* sizeof(this struct) */
    uint32_t abi_version;        /* engine's version, for the consumer's check */
    uint32_t revision;           /* model revision — see §5 conflict detection */
    uint32_t test_count;
    uint32_t test_offset;        /* -> cdi_test_record[test_count] */
    uint32_t string_pool_offset;
    uint32_t string_pool_len;
    uint32_t total_len;
} cdi_test_snapshot_header;

/* A string is (offset,len) into the pool. No fixed sizes. No truncation. Ever. */
typedef struct cdi_str { uint32_t offset; uint32_t len; } cdi_str;

typedef struct cdi_test_record {
    uint32_t size;
    uint32_t test_id;            /* stable identity — the mutation address (§5) */
    cdi_str  name, cut, category, justification, oracle_reason;
    uint32_t oracle_class, oracle_kind, last_result;
    uint32_t has_expected_return; int64_t expected_return;
    uint32_t input_count,           input_offset;
    uint32_t stub_count,            stub_offset;
    uint32_t expected_global_count, expected_global_offset;
    uint32_t requirement_count,     requirement_offset;
    uint32_t call_order_count,      call_order_offset;   /* E3 — cdi_str[] */
} cdi_test_record;
```

**Pagination** applies only to history (§9), which is the sole unbounded collection. Tests per unit are
bounded by the unit's function count and fit one buffer comfortably (16,606 tests across 154 units ≈ 108
tests/unit).

---

## 5. Mutation API — one entry point, typed intents, atomic batches

### 5.1 Why one export and not twenty

The brief proposed `UpdateInput`, `UpdateExpectedValue`, `UpdateStub`, `UpdateMetadata`… as separate exports.
Rejected, for the header's own stated reason:

> *Every foreseeable capability arrives as a new "kind" value on an existing entry point — which is a MINOR
> bump. If we ever find ourselves reaching for MAJOR, that is a signal we designed the wrong SHAPE.*

Twenty exports means a **new export for every future field, forever**, and per-field calls reintroduce the
chattiness the doctrine bans. One entry point carrying **typed intent records** gives the same expressiveness,
extends by adding `kind` values, and makes edits **atomic** — which is what undo/redo and crash-safety need.

**This is not a property bag.** Every edit is a named, typed record with a defined payload. Intent is
explicit; only the *transport* is unified.

```c
CDI_API cdi_status CDI_CALL cdi_project_apply_edits(
        cdi_project project, const char* cut_name,
        const void* edit_buffer, uint32_t edit_buffer_len,
        cdi_edit_result* out_result);

typedef struct cdi_edit_result {
    uint32_t size;
    uint32_t applied_count;
    uint32_t failed_index;      /* index of the first rejected edit, else 0xFFFFFFFF */
    uint32_t failed_reason;     /* CDI_EDIT_ERR_* */
    uint32_t new_revision;      /* the model revision after this batch */
    cdi_str  detail;            /* human-readable, into the batch's own string pool */
} cdi_edit_result;
```

**Atomicity: all-or-nothing.** A rejected edit leaves the model untouched. A partially-applied batch would
make undo unimplementable and corrupt state on validation failure.

### 5.2 Edit kinds — intent, not implementation

```c
/* Test lifecycle */
#define CDI_EDIT_CREATE_TEST            1   /* payload: name, category */
#define CDI_EDIT_DELETE_TEST            2   /* test_id */
#define CDI_EDIT_RENAME_TEST            3   /* test_id, name */
#define CDI_EDIT_CLONE_TEST             4   /* test_id -> new name */
#define CDI_EDIT_REORDER_TEST           5   /* test_id, new_index */
#define CDI_EDIT_MOVE_TEST              6   /* test_id, target cut_name */

/* Inputs */
#define CDI_EDIT_SET_INPUT             10   /* kind(param|global), target, type_text, value */
#define CDI_EDIT_REMOVE_INPUT          11

/* Expected */
#define CDI_EDIT_SET_EXPECTED_RETURN   20
#define CDI_EDIT_CLEAR_EXPECTED_RETURN 21
#define CDI_EDIT_SET_EXPECTED_GLOBAL   22
#define CDI_EDIT_REMOVE_EXPECTED_GLOBAL 23

/* Stubs — the M5 surface (E2) */
#define CDI_EDIT_SET_STUB_RETURN       30   /* configure_return, return_value */
#define CDI_EDIT_SET_STUB_SEQUENCE     31   /* int64[] */
#define CDI_EDIT_SET_STUB_ARG_RULES    32   /* cdi_arg_rule[] */
#define CDI_EDIT_SET_STUB_CALL_BOUNDS  33   /* has_min/min/has_max/max */
#define CDI_EDIT_CLEAR_STUB_BEHAVIOUR  34
#define CDI_EDIT_SET_CALL_ORDER        35   /* cdi_str[] — E3 */

/* Metadata */
#define CDI_EDIT_SET_CATEGORY          40
#define CDI_EDIT_SET_JUSTIFICATION     41
#define CDI_EDIT_SET_REQUIREMENTS      42
```

Every record opens with `{uint32_t size; uint32_t kind; uint32_t test_id;}`; payload follows, strings as
`cdi_str` into the batch's pool. **An unknown `kind` returns `CDI_STATUS_UNSUPPORTED` with `failed_index`
set** — so a newer client against an older engine fails precisely and recoverably, never silently.

### 5.3 Persistence and conflict detection

```c
CDI_API cdi_status CDI_CALL cdi_project_save_test_model(cdi_project project, const char* cut_name,
                                                        const char* path, uint32_t* out_revision);
CDI_API cdi_status CDI_CALL cdi_project_load_test_model(cdi_project project, const char* path,
                                                        uint32_t* out_revision);
CDI_API cdi_status CDI_CALL cdi_project_get_test_revision(cdi_project project, const char* cut_name,
                                                          uint32_t* out_revision);
```

`revision` increments on every applied batch. A client may pass its last-known revision in the batch header;
a mismatch returns **`CDI_STATUS_CONFLICT`** rather than clobbering a concurrent change. This is what makes
two Studio instances on one project safe, and it costs one `uint32_t`.

**Undo/redo** (Stage 7 blocker B3) is a client concern, enabled by this shape: the UI retains the inverse
batch for each applied batch. The ABI needs nothing further — which is why the atomic-batch design closes B3
without an ABI feature.

---

## 6. Rich stub ABI

```c
typedef struct cdi_arg_rule { int32_t arg_index; int64_t arg_value; int64_t return_value; } cdi_arg_rule;

typedef struct cdi_stub_record {
    uint32_t size;
    cdi_str  name;
    uint32_t configure_return;  int64_t return_value;
    uint32_t expect_called;     int64_t expected_call_count;
    uint32_t sequence_count,  sequence_offset;   /* -> int64_t[]      */
    uint32_t arg_rule_count,  arg_rule_offset;   /* -> cdi_arg_rule[] */
    uint32_t has_min_calls;   int64_t min_calls;
    uint32_t has_max_calls;   int64_t max_calls;
    uint32_t return_type_class;                  /* see below */
} cdi_stub_record;
```

| Concern | Resolution |
|---|---|
| **Ownership** | The engine owns the snapshot buffer's *contents*; the **caller owns the memory** it supplied. No free function, no leak surface. Edit buffers are caller-owned throughout. |
| **Memory layout** | Counts + offsets, never pointers. The buffer is position-independent, copyable and cacheable. |
| **Versioning** | `size` prefix ⇒ new fields append forever. A 1.10 client reading a 1.12 buffer stops at its own `size` and is correct. |
| **Future compatibility** | `return_type_class` (integer / float / pointer / aggregate) is included **now**, though only integers are representable today. It lets the UI implement Stage 5.3 §3.5 type gating honestly, and it is the field the deferred float work will extend rather than add. |

**Recorded gap carried forward:** every rich-stub value is `int64_t` because the engine model is
integer-only. The ABI must not pretend otherwise; `return_type_class` is how it tells the truth.

---

## 7. Execution ABI (0b) — the one new handle

A run has a **lifetime** (start → progress → complete/cancel), so by the header's own rule it earns a handle.
It is the only one added.

```c
typedef struct cdi_run_s* cdi_run;

CDI_API cdi_status CDI_CALL cdi_run_begin(cdi_project project, const cdi_run_request* request,
                                          cdi_run* out_run);
CDI_API cdi_status CDI_CALL cdi_run_wait(cdi_run run, uint32_t timeout_ms);
CDI_API cdi_status CDI_CALL cdi_run_cancel(cdi_run run);      /* THREAD-SAFE — see §8 */
CDI_API cdi_status CDI_CALL cdi_run_read_results(cdi_run run, void* buffer, uint32_t len,
                                                 uint32_t* out_required);
CDI_API cdi_status CDI_CALL cdi_run_close(cdi_run run);
```

Selection is expressed by identity (`source_unit`, `cut`, `name`), never by index — raw indices never escape
the orchestrator, per ADR-028. History and CBT follow the same snapshot pattern:

```c
CDI_API cdi_status CDI_CALL cdi_history_read(cdi_project project, const cdi_history_query* query,
                                             void* buffer, uint32_t len, uint32_t* out_required);
CDI_API cdi_status CDI_CALL cdi_selection_compute(cdi_project project, const cdi_change_set* changes,
                                                  uint32_t strategy, uint32_t policy,
                                                  void* buffer, uint32_t len, uint32_t* out_required);
```

`cdi_history_query` carries `offset` + `max_count` — history is the one genuinely unbounded collection
(`TestCase.history` grows per run), so it is the one place pagination is mandatory.

---

## 8. Thread-safety contract

| Rule | |
|---|---|
| **Default** | Every export is **single-threaded per engine handle**. The caller serializes. Two concurrent calls on one `cdi_engine` is undefined behaviour. |
| **Always safe** | `cdi_get_abi_version`, `cdi_status_message` — pure, no engine state. |
| **Explicitly thread-safe** | **`cdi_run_cancel` only.** It may be called from any thread while `cdi_run_wait` is in progress. This is the *entire* concurrent surface. |
| **Cancellation mechanism** | An explicit thread-safe export — **not** a shared memory flag. A marshalled `bool` is copied by value and would silently never cancel (Stage 7 N6). |
| **Callback thread** | Callbacks are invoked on the engine's worker thread, never the caller's. |
| **Re-entrancy** | Calling any export from inside a callback is undefined **except** `cdi_run_cancel`. |
| **Shutdown ordering** | `cdi_engine_shutdown` requires **no call in flight and every `cdi_run` closed**. Sequence: cancel → wait → `cdi_run_close` → `cdi_project_close` → `cdi_engine_shutdown`. Violating this is UB, and it is the app-exit crash from Stage 7 N1. |
| **Enforcement** | The engine asserts single-threaded entry in debug builds. An unenforced rule is a rule that will be broken. |

---

## 9. Callback contract

```c
typedef void (CDI_CALL *cdi_progress_fn)(const cdi_progress_event* ev, void* user_data);

typedef struct cdi_progress_event {
    uint32_t size;
    uint32_t sequence;      /* monotonic — gaps are detectable */
    uint32_t phase;         /* CDI_PHASE_* */
    uint32_t completed, total;
    cdi_str  detail;        /* valid ONLY for the duration of the call */
} cdi_progress_event;
```

| Concern | Contract |
|---|---|
| **Registration** | Per-operation, in `cdi_run_request`. **No global register/unregister** — that would create an unregistration race against an in-flight callback. |
| **Lifetime** | The function pointer must remain valid from `cdi_run_begin` until `cdi_run_close` returns. **The caller is responsible for GC-rooting it** (Stage 7 N3); a collected delegate is a hard crash. |
| **Thread context** | Engine worker thread. The caller must post asynchronously to its UI thread — **never synchronously**, which deadlocks against a waiting UI (N4). |
| **Exceptions** | A callback must **never** propagate an exception into native code — UB. Callers wrap in catch-all (N5). |
| **Ordering** | Monotonic `sequence`; events may be **coalesced** under load but never reordered. Consumers must tolerate gaps. |
| **Data validity** | `ev` and its strings are valid **only for the duration of the call**. Copy what you keep. |
| **Reentrancy** | Only `cdi_run_cancel` may be called from within a callback. |
| **Logging/diagnostics** | **Not** callbacks. Diagnostics are *data* in a result buffer, per the header's existing status-vs-diagnostic rule. A parse error is not an ABI event. |

---

## 10. Error model

Existing eight codes retained unchanged. Four added — all additive:

```c
#define CDI_STATUS_BUFFER_TOO_SMALL      8   /* two-call size query; out_required is set */
#define CDI_STATUS_CANCELLED             9   /* operation cancelled; partial results may be readable */
#define CDI_STATUS_CONFLICT             10   /* stale revision — model changed underneath */
#define CDI_STATUS_INVALID_EDIT         11   /* batch rejected; see cdi_edit_result.failed_index */
```

**No global last-error function.** A `GetLastError` is thread-affine state, and with a serialized worker it
would attribute one call's failure to another. Extended detail travels **in the result structure of the call
that failed** — `cdi_edit_result.detail`, `cdi_run_result.detail`.

**The status/diagnostic distinction is preserved absolutely.** A failing *test* is not a failing *call*: a run
that executes 40 tests and sees 2 fail returns `CDI_STATUS_OK`. Conflating them is how tools become unable to
report 500 findings.

| Class | Codes | UI response |
|---|---|---|
| Recoverable | `BUFFER_TOO_SMALL`, `CONFLICT`, `INVALID_EDIT`, `CANCELLED` | Retry / reconcile / report inline |
| Capability | `UNSUPPORTED` | Disable the action, state *why* |
| Fatal | `INTERNAL_ERROR`, `OUT_OF_MEMORY`, `NOT_INITIALIZED` | Degraded mode, offer restart |
| Handshake | `ABI_VERSION_MISMATCH` | Refuse to start, state both versions |

---

## 11. Versioning & capability discovery

Capability discovery closes E10 — the failure that produced two blind spots. The UI must be able to **ask**
rather than assume.

```c
CDI_API cdi_status CDI_CALL cdi_engine_get_capabilities(cdi_engine engine,
                                                        cdi_capability_set* out_caps);

typedef struct cdi_capability_set {
    uint32_t size;
    uint64_t flags;        /* CDI_CAP_* bits */
    uint32_t reserved0, reserved1;
} cdi_capability_set;

#define CDI_CAP_TEST_READ_SNAPSHOT   (1ull << 0)
#define CDI_CAP_TEST_MUTATION        (1ull << 1)
#define CDI_CAP_RICH_STUBS           (1ull << 2)
#define CDI_CAP_BUILD_AND_RUN        (1ull << 3)
#define CDI_CAP_HISTORY              (1ull << 4)
#define CDI_CAP_CHANGE_SELECTION     (1ull << 5)
#define CDI_CAP_MULTI_ENVIRONMENT    (1ull << 6)
#define CDI_CAP_COVERAGE             (1ull << 7)
#define CDI_CAP_FLOAT_EXPECTATIONS   (1ull << 8)   /* declared now, unset until the model supports it */
```

This maps 1:1 onto the managed `BackendCapability` enum already in `BackendGateway.cs`, which reports
capabilities with a *reason*. The gateway stops hard-coding its four "unavailable" entries and starts asking
the engine — the honest version of the pattern it already implements.

**Evolution rules:** new fields append after `size`; new functions are additive; new behaviour arrives as new
`kind`/`flag` values; **MAJOR is never incremented.** A client checks `M == major && m >= minor`, then
consults capabilities for anything optional.

---

## 12. Collections audit — fixed vs dynamic

| Item | Today | Becomes | Why |
|---|---|---|---|
| `cdi_engine_info`, `cdi_project_info` scalars | fixed | **fixed** | Small, bounded, single-item queries |
| `char name[96]` in test/stub/input | fixed | **`cdi_str` into a pool** | Truncation is silent data loss on a write round-trip (Stage 7 §0.4) |
| `justification[192]`, `oracle_reason[192]` | fixed | **`cdi_str`** | Prose fields; 192 is arbitrary and will be hit |
| Inputs / stubs / expected globals / requirements | per-element getters | **records in one snapshot** | Doctrine (§0); ~100k transitions → ~154 |
| Return sequences, argument rules, call order | absent | **offset arrays** | Variable-length by nature |
| History | absent | **paginated snapshot** | The only unbounded collection |
| Handles | 2 | **3** (`+cdi_run`) | A run has a lifetime; nothing else new does |

**No arbitrary limits anywhere in the new surface.** Every collection is `count` + `offset`, every string is
`offset` + `len`.

---

## 13. Performance

| Scenario | Today | Designed |
|---|---|---|
| Load 16,606 tests (154 units) | ~100k transitions | **154** (one per unit, lazily on expand) |
| Read one function's tests | ~30 calls | **1** |
| Save an edited test | impossible | **1** (batch) |
| Save 50 edits (bulk retag) | impossible | **1** |
| Read 100 history records | impossible | **1** paginated call |
| Progress during a 40-test run | impossible | Coalesced events, engine-paced |

**Streaming is deliberately not offered.** Results become readable when the run completes or is cancelled;
progress arrives via callback. Streaming partial result buffers would add a lifetime problem (a buffer valid
across calls) for no user-visible gain at these sizes.

---

## 14. Migration plan

| Step | Version | Contents | Unblocks |
|---|---|---|---|
| **0a.1** | 1.10 | `cdi_project_read_tests` + snapshot layout + `cdi_str` pool + `cdi_stub_record` (rich fields) + `cdi_engine_get_capabilities` | Test Editor **read**, rich stub display, honest capability reporting |
| **0a.2** | 1.10 | `cdi_project_apply_edits` + edit kinds + `save/load_test_model` + revision/conflict | Test Editor **authoring** → **Phase 4 unblocked** |
| **0b.1** | 1.11 | `cdi_run_*`, progress callback, cancellation, results snapshot | Run, Results, Progress |
| **0b.2** | 1.11 | `cdi_history_read`, `cdi_selection_compute`, coordinator | History, Diff, Run Impacted → **Phase 5 unblocked** |

**Sequencing note:** 0a.1 delivers standalone value — a read-only Test Editor showing rich stubs — so Phase 4
UI work can begin against real data before mutation lands.

**Deprecation:** the existing per-element test getters **remain, indefinitely**. Removing them would be a
MAJOR bump, which this project has committed never to make. They are marked superseded in `ABI.md` and
excluded from new client code by review rule.

---

## 15. Breaking change assessment

| Change | Breaking? |
|---|---|
| New exports (all of §4–§11) | **No** — additive |
| New structs | **No** — new types |
| New status codes | **No** — existing codes unchanged; clients already treat non-zero as failure |
| New capability flags | **No** — new bits in a new struct |
| `cdi_str` replacing fixed buffers | **No** — only in *new* structs; existing structs untouched |
| Existing getters | **No** — unmodified |
| One new handle (`cdi_run`) | **No** — new type |

> **Breaking changes: ZERO. MAJOR remains 1.** Deployed clients built against 1.9 continue to work against a
> 1.11 engine with no recompilation.

`ABI.md` — the governing policy document — must be updated in the same change, since it wins over the header
by the header's own statement.

---

## 16. ABI readiness report & verdict

| Criterion | Status |
|---|---|
| Every capability the approved product needs is exportable | ✅ §1 matrix fully covered |
| No JSON reading required by managed code | ✅ §3 — read + edit surfaces are complete |
| No engine state duplicated managed-side | ✅ snapshots are transient; the engine owns the model |
| No silent truncation | ✅ §12 — `cdi_str` pool throughout |
| No unbounded native transitions | ✅ §13 — ~650× reduction on project load |
| Lifetime model explicit | ✅ §6, §8 — caller owns memory; one new handle |
| Thread safety unambiguous | ✅ §8 — exactly one concurrent-safe export |
| Callback contract complete | ✅ §9 — rooting, threading, ordering, reentrancy, exceptions |
| Error model complete | ✅ §10 — status vs diagnostic preserved |
| Capability discovery | ✅ §11 |
| Backward compatible | ✅ §15 — zero breaking changes |
| Stage 7 blockers closed | ✅ B1 §5, B2 §6, B3 §5.3, B4 §8–§9 |

### Verdict

> **GO.** The specification closes all four Stage 7 blockers, requires zero breaking changes, and is
> deliverable as two additive MINOR bumps. **Begin 0a.1 immediately** — it is the programme's long pole and
> delivers standalone value (rich-stub read) before mutation lands.

### Three notes for the implementing team

1. **`ABI.md` is the governing document** by the header's own declaration and must be updated alongside. If
   this specification and `ABI.md` disagree, `ABI.md` wins and this document is wrong.
2. **The chattiness fix is a return to doctrine, not a new idea.** The header already forbade per-element
   getters and explained why; the test API drifted. Framing it that way should make review fast.
3. **Add an ABI round-trip test with over-length strings on day one.** The 96-byte truncation was invisible
   for as long as the surface was read-only; it becomes data loss the moment writes exist. That test is the
   cheapest insurance in this specification.
