# Architecture Review — Persistent Data Model, Before M16

**Purpose.** Confirm the canonical `TestModel` can support the remaining roadmap (M16
Certification & Reporting, M17 additional execution backends, M18 CanDoIt UI) **without a breaking
schema change**. This is a review, not an implementation. No engine or reporting code is written
here.

**Method.** The *persisted* schema is the real contract, so this review is grounded in what
`TestModel/src/serialization.cpp` actually reads and writes — not merely the in-memory structs.
Anything not serialized is called out as **transient (derived)**, because a report or UI that must
run "from a saved project" can only rely on persisted data (plus deterministic re-derivation from
persisted source).

---

## 0. The schema as actually persisted today

`serialize(TestProject)` emits, and `deserialize` reads back:

```
TestProject { schema_version, name, profile_id, source_unit,
              cuts[], stub_sigs[], extern_globals[], coverage_enabled, cases[] }
  CutInfo   { name, return_type, returns_void, returns_scalar, params[], output_globals[], source }
  StubSig   { name, return_type, returns_void, returns_scalar, params[] }
  ParamSig  { name, type }
  TestCase  { id, name, cut, category, inputs[], stubs[], oracle,
              requirement_links[]  (free-text strings),
              justification, last_result,
              coverage_blocks[]    (fired coverage-point ids),
              history[] }
    InputValue      { kind, target, type, value }
    StubConfig      { name, configure_return, return_value, expect_called, expected_call_count }
    OracleSpec      { classification, kind, reason, has_expected_return, expected_return,
                      expected_globals[], user_expression }
    ExecutionRecord { backend, timestamp, result, has_actual_return, actual_return, detail }
```

**Transient / derived (NOT persisted):**
- **Verification Score** (M15) — lives only in `SelectionResult`.
- **Coverage plan** (id → line / kind / condition text) and **coverage summary** (percentages) —
  recomputed by re-instrumenting `CutInfo.source`. Only the *fired ids* (`coverage_blocks`) are
  stored.
- **VerificationReport** (M11) and **SelectionResult** (M15) — run outputs, not project state.

**Two structural properties that make this safe to evolve (proven by reading the (de)serializer):**
1. **Missing fields default.** Every reader uses `str_at/int_at/bool_at(..., default)`, so a document
   written before a field existed deserializes cleanly. `migrate()` is the hook for anything an
   older document needs rewritten (currently a no-op v0→v1).
2. **Unknown fields are ignored.** The reader pulls only the keys it knows. Adding a new key never
   breaks an older reader (older reader is *lossy* on save — it drops keys it doesn't know — but
   never *fails*). This is the exact definition of an additive schema.

Consequence: **any new field or collection with a sensible default can be added at the milestone
that needs it, without a breaking change.** The rest of this review uses that fact repeatedly.

---

## 1. Per-model review

For each model: (1) what it stores, (2) which milestone consumes it, (3) what's missing, (4) can it
be added additively, (5) placeholder needed now?

### TestProject
1. Identity + render context for one TU: `name`, `profile_id`, `source_unit`, CUT signatures/source,
   stub signatures, external globals, `coverage_enabled`, the test `cases`, and `schema_version`.
2. **M16** iterates `cases` for the traceability matrix and groups by `cut`. **M18** loads it as the
   top-level document object.
3. **Missing:** (a) no first-class **requirements registry** — requirements exist only as free-text
   strings on each case; (b) no stable **project id/uuid** for a UI managing many projects;
   (c) no persisted **coverage plan** for standalone reports.
4. All additive: add `requirements[]`, `id`, `coverage_plan` as new keys with empty/derived defaults.
5. **No placeholder required now.** These are M16/M18 concerns whose *shape* is designed there;
   pre-committing an empty `requirements[]` buys nothing because the schema already tolerates it
   later (§4).

### TestCase
1. The canonical test: `id`, `name`, `cut`, `category`, `inputs`, `stubs`, `oracle`,
   `requirement_links`, `justification`, `last_result`, `coverage_blocks`, `history`.
2. **M16** reads every field for evidence. **M17** appends to `history` per backend. **M18** renders
   it as the primary row/detail object.
3. **Missing (for richer reporting/UI, all optional):** persisted **verification score** + the
   **selection decision** (kept/removed + reason) from M15; a **stable requirement-id** form of
   `requirement_links` (see RequirementLink).
4. Additive: add `verification_score`, `selection`, `requirement_ids` as new keys.
5. **No placeholder required now.** `id` already gives the UI a stable key; the rest are additive.

### RequirementLink  ← the one finding that matters most
1. **Today this is not a model — it is `vector<std::string>` of requirement *descriptions*** (the
   `TestRequirement.description` text the strategy produced), stored as `requirement_links[]`.
2. **M16** is the primary consumer: the Requirement Traceability Matrix and Requirements Import both
   need requirements as **first-class entities with stable identity**.
3. **Missing:** a stable **requirement id**, and requirement attributes (source, importance/ASIL,
   status, external key for ReqIF/DOORS/CSV import). Free-text descriptions are not stable keys — a
   reworded description silently breaks a link.
4. **Additive, and cleanly so:** M16 introduces a `requirements[]` registry on `TestProject`
   (`{ id, text, source, importance, asil, status, external_key }`) and links tests by id via a new
   `requirement_ids[]` field, *keeping* `requirement_links[]` as human labels. Nothing existing is
   removed or retyped. There is **nothing to retrofit**, because requirements do not yet exist as
   entities — M16 creates them with ids from day one, which is exactly the case that avoids
   ID-migration pain.
5. **No placeholder now**, but this is **M16's first data-model task** and is called out as such.

### OracleSpec
1. `classification` (Automatic/StubDriven/UserRequired/Unknown), `kind` (None/Golden/User/
   Specification), `reason`, and expected values (`has_expected_return`+`expected_return`,
   `expected_globals[]`, `user_expression`).
2. **M16** reports oracle provenance ("was this checked automatically, by golden baseline, or by a
   human-specified value?") — the Regression-vs-Correctness distinction the certification story
   depends on. **M18** filters/badges by class & kind.
3. **Nothing missing** for M16–M18. (Struct/array expected values are a known non-scalar limitation,
   orthogonal to reporting.)
4. Additive if ever needed.
5. No.

### ExecutionRecord
1. One run of one test: `backend`, `timestamp` (deterministic label), `result`, `actual_return`,
   `detail`. `TestCase.history[]` is the append-only log; `last_result` is the latest.
2. **M16** builds execution history and (by inference) regression history. **M17** writes one record
   per backend — this is the seam that keeps backends out of `TestCase`. **M18** shows history and
   groups by run.
3. **Missing (all optional):** (a) an explicit **`run_id`** to group records *across tests* into one
   verification run (M16 regression history, M18 grouping by run); (b) an explicit
   **`is_regression`** flag so regression history is stored, not re-inferred; (c) a structured
   **`metadata`** bag (key→value) for **backend-specific** data M17 target/sim backends produce
   (timing, cycles, memory, target id, toolchain version). Today only the free-text `detail` exists.
4. Additive: `run_id`, `is_regression`, `metadata[]` are new keys; old records default (empty / not-a-
   regression). History is append-only, so old records legitimately lack them.
5. **No placeholder mandated**, but these three are the strongest "add at M16/M17" candidates and are
   shape-stable — see §5.

### Coverage (evidence)
1. Persisted: per-test **fired point ids** (`coverage_blocks`) + project **`coverage_enabled`**.
   Derived: the **plan** (id→line/kind/condition) and **summary** (statement/decision/branch/
   condition %) via re-instrumenting `CutInfo.source`.
2. **M16** needs Requirement↔Coverage and coverage evidence per requirement. **M18** shows coverage
   badges/%. **M15** already consumes per-test ids for minimization.
3. **Missing for *standalone* evidence:** the plan is not persisted, so a report generated purely
   from a saved project must re-instrument to learn what each id *means*. That is deterministic
   (same source → same ids), but it (a) couples reporting to the instrumentor and (b) risks id drift
   if a future MC/DC increment changes id allocation for the same source.
4. Additive: persist a `coverage_plan` (id→{line,kind,text}) on the project or per-cut.
5. **No placeholder now**, but **recommended in M16**: certification evidence should be
   *self-describing and reproducible*, which argues for persisting the plan next to the fired ids.

### Verification Score (M15)
1. **Transient.** The six-factor score + keep/remove reason live in `SelectionResult`, not on the
   TestCase.
2. **M16** would show why each test was retained/removed (selection rationale is certification-
   relevant); **M18** would display/sort by score.
3. **Missing from persistence** — by design (M15 delivered selection, not persistence of scores).
4. Additive: add `verification_score{...}` + `selection{status,reason}` to TestCase.
5. **No placeholder now** — the factor set could still evolve; freezing its persisted shape
   prematurely is the *cause* of migration pain, not the cure.

### Stub configuration
1. Per-test `StubConfig` (return config + call-count expectations) and per-project `StubSig`
   (signatures for rendering). Fully persisted.
2. **M16** reports stub-driven oracle evidence; **M17** renders stubs unchanged per backend; **M18**
   shows/edit stubs.
3. **Nothing missing** for M16–M18. (Richer stub behaviors — sequences, per-call returns — are an
   independent feature, additive to `StubConfig`.)
4. Additive.
5. No.

### Execution backend metadata
1. Captured as `ExecutionRecord.backend` (a string) — and **nothing on `TestCase`**, which is
   correct: the test is backend-independent; only its *runs* name a backend.
2. **M17** is the consumer: multiple backends, each writing records.
3. **Missing:** structured per-backend metadata (see ExecutionRecord #3) and, optionally, a
   **validation-level** label (e.g., Level-1 tricore-gcc vs host-msvc vs licensed ctc) — though the
   backend string already encodes this.
4. Additive (the `metadata[]` bag covers it).
5. No — the `TestCase`/`ExecutionRecord` split already satisfies the M17 invariant.

---

## 2. M16 validation — can the model produce it without redesign?

| Certification/traceability output | Answerable from persisted model? | Notes |
|---|---|---|
| Requirement Traceability Matrix | **Yes, after M16 adds a `requirements[]` registry** | The links exist as text today; M16 promotes them to ids (additive). |
| Test ↔ Requirement links | **Yes today** | `TestCase.requirement_links[]`; hardened by requirement ids. |
| Requirement ↔ Coverage links | **Yes** (join `requirement_links` × `coverage_blocks`) | Self-describing reports want the persisted **coverage plan** (additive). |
| Requirement ↔ Oracle links | **Yes today** | join `requirement_links` × `oracle`. |
| Requirement ↔ Execution History | **Yes today** | join `requirement_links` × `history`. |
| Requirement ↔ Regression History | **Derivable today; better with `run_id`+`is_regression`** | A regression = a `fail` on a test that carries a golden/user baseline; storing it explicitly avoids re-inference. |
| Certification evidence | **Yes, with two additive aids** | Persist the **coverage plan** (reproducible evidence) and optionally a **validation-level**; oracle provenance is already present. |

**M16 verdict:** producible **without redesign**. M16's own first task is the additive
`requirements[]` registry + requirement ids; two further additive aids (persist coverage plan;
`run_id`/`is_regression` on records) make the evidence self-describing. None of these touch or
retype an existing field.

## 3. M17 validation — multiple execution backends

- **TestCase remains backend-independent:** confirmed — no backend field exists on `TestCase`; the
  binding to a backend lives only on `ExecutionRecord`. ✔
- **Backend-specific metadata without changing TestCase:** confirmed — new backends append
  `ExecutionRecord`s; per-backend detail belongs there. ✔
- **Additional metadata needed now?** Not *required*. For rich target/sim reporting, add an optional
  structured `metadata[]` (and possibly `validation_level`) to `ExecutionRecord` — additive, and the
  cleanest single M17 addition. `TestCase` is untouched.

**M17 verdict:** supported **without redesign**; one optional additive field (`ExecutionRecord.
metadata`) recommended when M17 lands.

## 4. M18 validation — CanDoIt UI

- **Stable IDs:** `TestCase.id` (int, stable per project) ✔. CUTs/stubs keyed by name ✔.
  Requirements get ids in M16 ✔. **Gap:** `TestProject` has no id — add optional `id`/uuid
  (additive) if the UI manages many projects. `ExecutionRecord` has no id — the UI keys by
  `(test.id, index)` or the new `run_id`.
- **Sorting / filtering / search / grouping:** every dimension a UI needs is a persisted scalar or
  list — `category`, `cut`, `last_result`, `oracle.classification`/`kind`, `requirement_links`,
  history results, and coverage (from `coverage_blocks`). No redesign needed.
- **Display everything from the persistent model?** **Almost.** Three things are derived, not stored:
  (a) coverage *semantics* (plan) — re-instrument or persist (recommended); (b) verification *score*
  — persist if the UI must show it without re-running selection; (c) project/requirement **rollup
  summaries** (total coverage %, pass rate) — compute in the UI, or cache (optional). All additive.

**M18 verdict:** supported **without redesign**; the UI can be built directly on the persisted model,
with the same additive aids that help M16 (persist coverage plan; optionally persist score) improving
"display from saved project" fidelity.

## 5. Versioning — is evolution guaranteed additive?

Yes, and it is a property of the code, not a hope:
- New fields default on read; unknown fields are ignored (§0). So every recommendation in this review
  is a **new key with a default** — none removes, renames, or retypes an existing key.
- `schema_version` + `migrate()` already exist for the one case that is *not* purely additive
  (reinterpreting/relocating a field). None of M16–M18's needs require that today.
- **The single latent non-additive risk** is `coverage_blocks`: fired ids are only meaningful against
  a specific instrumentation of the persisted source. If a future MC/DC increment changes id
  allocation, previously-saved ids could drift. **Mitigation (additive):** persist the coverage plan
  beside the ids so evidence is self-describing, and/or stamp an instrumentor version. Recommended in
  M16; not a break.

### Should placeholders be added *today*?
**No — and deliberately so.** The schema is provably additive, so pre-adding empty fields buys no
compatibility we don't already have, while committing to a *shape* before the consuming milestone
designs it is itself a source of churn (the requirements registry, the verification-score shape, and
backend metadata all have real design decisions in M16/M17). The codebase's own precedent —
`CoverageMeta`, `ExecutionRecord`, and the oracle expected-value fields were defined ahead of their
engines — worked precisely because their shapes were already decided. The fields below are **not yet
decided**, so the disciplined choice is to add them *with* their milestone, not now.

The only fields whose shape is already stable and certain (`ExecutionRecord.run_id: string`,
`ExecutionRecord.metadata: (key,value)[]`) may be added at the very start of M16/M17 with zero risk;
they are listed as such rather than pre-empted here, to keep this review non-implementing.

## 6. Recommended additions (all additive; each at its milestone)

| # | Addition | Where | Milestone | Why |
|---|---|---|---|---|
| 1 | `requirements[]` registry `{id,text,source,importance,asil,status,external_key}` + `TestCase.requirement_ids[]` | TestProject / TestCase | **M16** | First-class requirement identity for the traceability matrix + Requirements Import. |
| 2 | Persist `coverage_plan` (id→{line,kind,text}) | TestProject or CutInfo | **M16** | Self-describing, reproducible certification evidence; decouples reports from re-instrumentation. |
| 3 | `run_id` + `is_regression` on `ExecutionRecord` | ExecutionRecord | **M16** | Store regression history and group records into runs instead of re-inferring. |
| 4 | `metadata[]` (key→value) [+ optional `validation_level`] | ExecutionRecord | **M17** | Backend-specific data (timing/memory/target/toolchain) without touching TestCase. |
| 5 | `verification_score{...}` + `selection{status,reason}` | TestCase | **M15-report / M16** | Show/sort selection rationale from a saved project. |
| 6 | Optional `id`/uuid | TestProject | **M18** | Stable identity when the UI manages many projects. |

Every row is a new key with a default; none is a breaking change.

---

## 7. Conclusion

The canonical `TestModel` already holds the substance M16–M18 need — tests, inputs, stubs, oracle
provenance (with the Regression-vs-Correctness distinction), coverage evidence, execution history,
and a strict `TestCase`/`ExecutionRecord` split that keeps tests backend-independent. Every gap
identified (a first-class requirements registry, a persisted coverage plan, run/regression/backend
metadata, persisted verification score) is an **additive** extension the serializer already tolerates
by construction, to be introduced at the milestone that designs its shape. No existing field must be
removed, renamed, or retyped; no migration is forced.

**Architecture confirmed frozen for M16–M18.**

The additions in §6 are extensions *within* the frozen model, not redesigns of it. M16 may begin,
starting with the additive `requirements[]` registry (§6 #1).
