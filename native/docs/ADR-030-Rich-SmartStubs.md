# ADR-030 — Rich SmartStubs (Wave B, Engine evolution)

**Status:** Proposed (investigation / architecture freeze for Wave B). **No code. No implementation.**
Implementation begins only after this ADR is accepted.

**Scope:** the FIRST planned Engine modification since ADR-028. It adds richer stub *behaviour* while
preserving every architectural guarantee of ADR-028 / ADR-029. Redesign target: **zero**.

**Context.** The generated harness ALREADY carries a runtime stub table — `generate_runtime_header()`
emits `cdi_stub { name; call_count; ret_value; ret_configured; last_args[8]; last_argc }`, keyed by name,
with `cdi_set_return(name,v)` / `cdi_call_count(name)` / `cdi_record_arg(...)`, and each generated stub body
already does *"record the call; if `ret_configured` return `ret_value`, else 0"*. So **single-value,
per-test stub returns already work today** (the driver calls `cdi_set_return` per test). The gap is
*richness*: a stub cannot return a **sequence** (different value per call), a **parameter-conditional**
value, or assert **call order** — and behaviour is fixed to one value at generation time. Rich SmartStubs
closes that gap by **extending the existing runtime seam**, not by inventing a new one.

**Scope boundary (important).** "Rich SmartStubs" = stub **behaviour** richness (return sequences,
parameter-conditional returns, call count/order expectations, per-execution configuration). It does **NOT**
cover changing the stub **set** — force-real / `DontStub` link-real, i.e. consuming Product `stub_decisions`
to *link a dependency's real definition instead of stubbing it*. That is a separate concern
(**Selective Linkage / harness composition**) requiring a multi-source harness; it is explicitly **out of
scope** here and recorded as a future milestone (§Risk / future extensions). Force-**stub** of a
normally-real function is a lighter generation change, treated as an optional §5 extension.

---

## 1. Investigated designs (Step 1)

| Option | Idea | Complexity | Perf | Binary compat | Determinism | Maintainability | Verdict |
|---|---|---|---|---|---|---|---|
| **A** Compile-time replacement | regenerate/recompile per override | high | recompile per change | breaks build-once | ok | poor | **Reject** — violates build-once/execute-many; slow |
| **B** Generated dispatch table | pick a stub impl at build time | med | build-time | recompile on change | ok | med | **Reject** — still compile-time selection; no per-execution override; subsumed by C |
| **C** Runtime registration *(extend the existing table)* | per-test config on the runtime stub table | **low** (seam exists) | O(1)–O(rules)/call | additive/gated | high | good | **RECOMMEND** |
| **D** Function-pointer table | driver sets a fn-pointer per stub per test | med | indirect call | user *code* must compile in → recompile | high | med | **Reject as primary** — arbitrary code forces recompilation; keep as a FUTURE hook for user-code stub bodies |
| **E** Generated wrapper layer | wrap each dependency call | med | indirect | — | ok | med | **Reject** — the existing stub functions ARE the wrapper; C extends them (E is redundant) |
| **F** Plugin architecture | load stub impls at runtime | very high | load cost | fragile | **non-deterministic** | poor | **Reject** — over-engineered; breaks determinism (D1); security/binary-compat hazards |

**Recommendation: C — Runtime Registration**, realized by *extending the existing generated runtime stub
table*. It is the minimal change (the seam already exists), keeps stub behaviour on the **data axis**
(no code change to alter a return sequence), preserves determinism, and adds zero cost when unused
(gated). D is retained only as a *future* extension for user-authored stub bodies (arbitrary code, which
inherently needs compilation).

## 2. Engine impact assessment (Step 2)

| Subsystem | Classification | Change |
|---|---|---|
| **Runtime header** (`generate_runtime_header`) | **EXTENDED** (gated) | richer `cdi_stub` (return **queue**, arg **rules**, call **order** log) + new registration fns. Emitted only when rich stubs are enabled → default path byte-identical |
| **Stub generator** (`gen_stub`/`gen_extern_stub`) | **EXTENDED** (gated) | stub body consults the richer table (queue/rule/order) when configured; the default (single-value/zero) path is byte-identical |
| **Harness renderer** (`render_test`/`render_suite`) | **EXTENDED** (gated) | renders the per-test rich stub setup (push sequence, add rule, expect order) only when a `StubConfig` carries rich fields |
| **Test model** (`StubConfig`, M10) | **EXTENDED** (additive) | new optional fields (return sequence, arg-rules, expected order); schema-version bump with defaults so v1/v2 documents load unchanged |
| **BuildSignature** (code axis) | **EXTENDED** | a per-project/environment **`rich_stubs_enabled`** flag joins the code axis (it changes generated code). Config *values* do NOT enter it |
| **DataFingerprint** (data axis) | **EXTENDED** | per-stub config *values* (sequences/rules/expectations) fold in as **test data** |
| **Execution** (dispatch / proc) | **UNCHANGED** | same per-index dispatch; stub setup happens inside the driver |
| **Compilation** (`IHarnessCompiler`) | **UNCHANGED** | same self-contained single-file compile command |
| **Build cache / BuildArtifact** | **UNCHANGED** | keyed on the code axis (now incl. the enable flag); artifacts stay immutable |
| **BuildSession / BuildApi / Orchestrator** | **UNCHANGED** | config flows via the TestCase model; no API change |
| **REDESIGNED** | **ZERO** | target met |

## 3. Architectural invariants (Step 3) — all preserved

| Invariant | Preserved? | Why |
|---|---|---|
| Product → BuildApi → Orchestrator → Engine | ✅ | change is inside the Engine; no boundary/API change; config flows via the model |
| Build once / execute many | ✅ | behaviour config is **data** (per-test, registered at runtime); enabling the *capability* is a one-time code-axis rebuild |
| Two-axis separation | ✅ **reinforced** | config values → DataFingerprint; the enable flag → BuildSignature |
| Identity execution | ✅ | dispatch unaffected |
| Immutable BuildArtifacts | ✅ | runtime table is per-process state, never in the artifact |
| Build cache correctness | ✅ | enable flag joins the code-axis key; config values do not |
| Compiler isolation | ✅ | same `IHarnessCompiler`, same command |
| Deterministic generation | ✅ | extended generation is deterministic; gated so default is byte-identical |
| Stable BuildSession API | ✅ | no API change for M5 |

**No invariant is weakened → the proposal is not rejected.**

## 4. Public API proposal (Step 4)

The SmartStub API is a **model-level configuration** (extended `StubConfig` on each `TestCase`) plus the
**generated runtime registration functions** (internal to the harness). No new BuildSession surface.

- **Registration:** per `TestCase`, per stub name — set a single return, a **return sequence**, one or more
  **arg-conditional rules** (`return X when argN == Y`), and **expectations** (call count, call order).
  A group helper may apply one config to a set of stub names ("override groups of functions").
- **Lifetime:** **per test** — the driver resets the table and registers the test's config before the CUT
  call; the process exits after the test (per-test isolation), discarding it. Overrides are inherently
  **temporary** (test-scoped).
- **Scope:** per stub **name**, per **test**. No cross-test leakage (per-process isolation).
- **Override precedence** (defined, deterministic): **arg-conditional rule** > **return sequence (next in
  queue)** > **single configured return** > **default (0)**.
- **Default behaviour:** unchanged — an unconfigured stub records the call and returns 0 (byte-identical to
  today).
- **Cleanup:** automatic (per-process isolation); no manual teardown.
- **Thread-safety:** the harness runs one test per process, single-threaded within a test → the table needs
  no locking. Concurrent stub calls from CUT-spawned threads are a **documented limitation** for M5 (a
  future thread-safe table is a noted extension).

## 5. Generation strategy (Step 5)

- **Generated:** the richer runtime header (table + registration fns), the stub bodies (consult the table),
  the driver's per-test registration calls.
- **Handwritten:** nothing. User input is **data** in the `StubConfig` model.
- **Runtime state:** the `cdi_stub` table per process/test — return queues, arg-rules, call counts, call
  order log.
- **BuildSignature (code axis):** the **`rich_stubs_enabled`** flag only (it changes generated code).
- **DataFingerprint (data axis):** the per-stub config **values**.
- **Does SmartStub configuration trigger recompilation?** **Architecturally, NO** — stub config is *data*,
  not code. It rides the data axis. It recompiles **today** only because test data is currently compiled
  into the driver (the D1 limitation); the future **data-driven harness (M6)** removes that, after which a
  stub-config change re-runs with **no rebuild**. Toggling the *capability* (`rich_stubs_enabled`) is the
  only thing that (correctly) recompiles.

## 6. Execution lifecycle (Step 6)

```
build      -> generate harness (rich runtime iff enabled) -> compile -> cached exe   [once per code-axis signature]
load       -> (none; the exe IS the built harness)
register   -> per test, in the driver: reset the stub table + register this test's stub config   <-- SmartStubs
execute    -> run the CUT; stub bodies consult the table (queue/rule/order), record calls          <-- SmartStubs
cleanup    -> per-process isolation discards the table (process exit); no manual teardown
```
SmartStubs participate **only** at *register* (driver test setup) and *execute* (stub bodies). Build, load,
and cleanup are unchanged.

## 7. Performance (Step 7)

- **Compile impact:** a few extra fields/functions in the runtime header + stub bodies → negligible;
  **only when enabled**.
- **Runtime overhead:** per stub call, a queue pop or a linear scan over that stub's arg-rules → O(rules),
  tiny; unconfigured stubs are unchanged.
- **Memory overhead:** a small bounded queue + rule list per stub; bounded, small.
- **Binary growth:** a few KB when enabled; **zero when disabled** (gated).
- **Cache implications:** the enable flag joins the code-axis key (a rich-stub project gets its own cache
  entry — correct); config values never touch the cache key. No correctness impact, minimal churn.

**Acceptable:** negligible overhead, zero cost when unused, no cache-correctness impact.

## 8. Migration strategy (Step 8)

- **Existing projects:** unchanged — `StubConfig` gains *optional* fields (schema-version bump with
  defaults); a pre-M5 project loads with no rich config → no rich stubs.
- **Existing generated harnesses:** **byte-identical** — the rich runtime is opt-in; the default path is
  untouched (the 186-harness corpus must stay 186/186 byte-identical).
- **Existing APIs:** BuildSession/BuildApi/Orchestrator **unchanged**; the model extension is additive.
- **Backward compatibility:** **full** — no breaking changes; older schema documents load unchanged.
- **Migration path:** **opt-in** — set `rich_stubs_enabled` + populate rich `StubConfig`; nothing else
  changes.

## 9. Testing strategy (Step 9)

- **Unit:** `StubConfig` model round-trip (rich fields); precedence logic (rule > sequence > single >
  default); registration-function semantics.
- **Integration:** a rich-stub harness — return sequence advances per call; arg-rule returns
  conditionally; call-order/count expectation passes/fails correctly.
- **Golden harness:** rendered rich-stub harness matches a golden.
- **Generated-code verification:** the emitted runtime/stub/driver C for rich config is valid and correct.
- **Byte-identity validation (HARD GATE):** every project **without** rich stubs renders byte-identically
  to pre-M5 — the whole corpus **186/186 byte-identical**. This is the gate that proves the change is
  additive.
- **Cache validation:** toggling `rich_stubs_enabled` → new cache key; a config-*value* change → same code
  key (rebuild today only via the data path).
- **Performance regression:** rich-stub harness runtime within tolerance of baseline.
- **Compatibility:** older schema documents load + render unchanged.

## 10. Risk assessment (Step 10)

| Risk | Severity | Mitigation |
|---|---|---|
| **Re-opening the Engine freeze** | High | Additive + **gated** changes; byte-identity corpus gate (186/186); this ADR is the Wave-B freeze; engine regression required |
| **Default path drifts (byte-identity breaks)** | High | Gate the rich runtime behind `rich_stubs_enabled`; the byte-identity test is a blocking gate, not advisory |
| **Two runtime-header variants to maintain** | Med | The rich variant is a strict superset of the plain one; generate plain as "rich minus extras", one source of truth, both tested |
| **Per-call rule scan cost** | Low | Bound the rule count; typical counts tiny; measure in the perf test |
| **CUT-spawned concurrent stub calls** | Low (M5) | Documented single-threaded-per-test limitation; thread-safe table is a future extension |
| **Future: force-real / DontStub link-real** | — | Out of scope (Selective Linkage / harness composition); a separate milestone; the runtime seam does not block it |
| **Future: user-code stub bodies** | — | Approach **D** (function-pointer hooks) attaches at the same runtime table; a later milestone |
| **Future: data-driven config (no rebuild)** | — | M6 (data-driven harness) makes stub-config changes rebuild-free; this ADR keeps config on the data axis so M6 requires no rework here |

## Final recommendation

**Adopt approach C — extend the existing generated runtime stub table (gated, opt-in).** It is the minimal
Engine change (the runtime seam already exists), preserves **every** ADR-028/029 invariant (verified in
§3), keeps stub **behaviour** on the **data axis** (§5), adds zero cost when unused, and is fully backward-
compatible with a byte-identity hard gate (§8–9). Redesign is **zero**; the only classifications are
EXTENDED (gated/additive) and UNCHANGED.

**Freeze for Wave B:** Rich SmartStubs = *behaviour* richness via runtime registration. Stub-*set* changes
(force-real / `DontStub` link-real) are **explicitly deferred** to a separate Selective-Linkage milestone.
User-code stub bodies (approach D) and rebuild-free config (M6 data-driven harness) are recorded extension
points.

**Do not implement until ADR-030 is accepted.** On acceptance, the first implementation task is the
model + gated runtime extension behind `rich_stubs_enabled`, gated by the 186/186 byte-identity corpus test.
