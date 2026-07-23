# P0 — TestEnvironment Foundation: Design Specification

**Status: IMPLEMENTATION-READY DESIGN. No code in this milestone's design phase.** This document, with
its five companions, is intended to let an engineer implement P0 directly **without making new
architectural decisions.** It conforms to the frozen architecture (`../architecture/*.md`) and does not
redesign it.

Covers **Task 1** (scope), **Task 2** (environment definition), **Task 5** (integration boundaries), and
**Task 8** (P0 risks). Companions: *Environment Persistence Specification.md* (Task 3), *Environment
Lifecycle Specification.md* (Task 4), *Environment Validation Specification.md* (Task 6), *P0 Test
Strategy.md* (Task 7), *P0 Completion Checklist.md* (Task 9).

---

## 0. Two decisions pre-made so the engineer inherits none

1. **Where it lives.** P0 is a **new product-layer module**, separate from the fixture `Environment`
   subsystem (`native/Environment`). This is mandatory per *Architecture Risks.md* R4 (do not overload the
   fixture subsystem). Suggested location: a new `native/Product` module. The P0 module **must not depend
   on `native/Environment`.**
2. **Persistence substrate.** Reuse the **existing JSON facility already used by the TestModel (M10/M16)**
   — same value type, same serializer. P0 introduces **no new JSON library and no new format family.**
   The TestModel's versioned-JSON-with-migration approach is the precedent P0 follows.

Everything below builds on these two.

---

## 1. P0 Scope (Task 1)

### 1.1 Included capabilities

A user (via any future front-end; P0 exposes the capability, not a UI) can:

- **Create** a `TestEnvironment` with a stable identity.
- **Configure identity** — name (+ optional description).
- **Configure SearchList** — source directories, include directories, preprocessor defines.
- **Configure Units Under Test** — the set of source files designated as UUTs.
- **Save** the definition to disk (atomically).
- **Reload** the definition from disk.
- **Verify round-trip** — a saved-then-reloaded definition is semantically identical to the original.

Plus the supporting persistence machinery required for those to be safe and durable: deterministic
serialization, schema versioning + migration path, unknown-field preservation, atomic save, validation,
and the lifecycle operations (create/load/modify/save/reload/delete/clone/import/export).

### 1.2 Excluded capabilities (deliberately, and where they go)

| Excluded from P0 | Belongs to |
|---|---|
| UI / any rendered surface | later (UI milestones) |
| Dependency View | P1 |
| Stub decisions / unit **roles** beyond "is a UUT" (StubbedDependent, DontStub, SBF) | P1 |
| CompilerConfiguration + "missing compiler" validation + any build | P2 |
| CoverageConfiguration | P2 |
| ExecutionConfiguration / running anything | P3 |
| UserCode | P4 |
| Multi-environment Project container | P5 |
| DataAPI / programmatic model query surface | P6 |
| Any change to the engine (Frontend/Analysis/Generation/Execution/…) | never in P0 |
| Invoking analysis, generation, parsing, or the flat C ABI | not in P0 |
| Persisting any derived/generated artifact (dependency graph, harness, results) | forbidden always |

### 1.3 Success criteria

P0 succeeds iff **all** of:

- S1. A `TestEnvironment` can be created, configured (identity, SearchList, UUTs), and saved.
- S2. A saved environment reloads into a model **semantically equal** to what was saved (round-trip, no
  loss).
- S3. Serialization is **deterministic**: the same model produces byte-identical canonical content
  (excluding explicitly non-canonical metadata — see Persistence Spec §Determinism).
- S4. The persisted file carries a **schema version**, and the loader has a defined behaviour for
  same / older / newer versions (migrate / migrate / refuse), never silent loss.
- S5. **Unknown fields are preserved** across load→save (forward compatibility).
- S6. Save is **atomic**: an interrupted save never corrupts the previously-good file.
- S7. Validation classifies every case in *Environment Validation Specification.md* with the specified
  severity and behaviour.
- S8. **The engine is byte-for-byte unchanged**; the P0 module does not depend on `native/Environment`.
- S9. **No generated/derived artifact is present** in the persisted file (intent only).

### 1.4 Failure criteria (any one fails P0)

- F1. Round-trip loses or reorders definition data.
- F2. Two saves of the same model differ in canonical content.
- F3. A newer-version file loads silently with fields dropped, or an older file fails to migrate.
- F4. A crash mid-save can leave the on-disk environment unreadable or partial.
- F5. Any engine source file changed, or the P0 module links the fixture `Environment` subsystem.
- F6. Any derived/generated data (parsed symbols, dependency graph, harness, resolved facts) appears in
  the persisted file.
- F7. Validation admits an invalid definition that the spec says must be rejected, or rejects a valid one.

### 1.5 What deliberately waits for P1

Unit **roles** and **stub decisions** are the headline P1 work and are explicitly out of P0. P0 stores
units as UUTs only. The schema **reserves** the `role` field name (default `"UUT"`) purely so P1 is an
additive change, but P0 neither sets non-UUT roles nor acts on them (see Risk R-P0-6).

---

## 2. Environment Definition (Task 2)

The **minimum** persistent `TestEnvironment` for P0. Only what the P0 capabilities require. Future objects
are **not** pre-declared as empty placeholders (that would violate "do not include future objects"); they
arrive later as additive keys, kept safe by the unknown-field-preservation policy (Persistence Spec).

### 2.1 Fields

| Field | Required? | Type (conceptual) | Purpose |
|---|---|---|---|
| `schema_version` | **Required** | integer | Format version; gates migrate/refuse. P0 = `1`. |
| `object_kind` | **Required** | string constant | Format discriminator, e.g. `"cdi.test_environment"`. Guards against loading a foreign JSON. |
| `id` | **Required** | stable opaque string (UUID) | Identity **independent of name and path**; assigned once at create; never changes on rename/move. |
| `name` | **Required** | string | Human-facing identity. |
| `description` | Optional | string | Free text. |
| `search_list.source_dirs` | Optional (may be empty) | ordered list of path strings | Directories of source files. |
| `search_list.include_dirs` | Optional (may be empty) | ordered list of path strings | Include search paths. |
| `search_list.defines` | Optional (may be empty) | ordered list of strings (`NAME` or `NAME=VALUE`) | Preprocessor defines. |
| `units` | Optional (may be empty) | ordered list of unit entries | The Units Under Test. |
| `units[].path` | Required within a unit | path string | The source file designated a UUT. |
| `units[].role` | **Reserved** | string, default `"UUT"` | P0 always `"UUT"`. Reserved for P1; preserved if present. |

**Ordering is part of the definition.** Lists are stored and reloaded **in order**; order is not
normalized away (it is user intent and it is required for determinism).

### 2.2 Required vs optional (summary)

- **Required to exist:** `schema_version`, `object_kind`, `id`, `name`.
- **Optional / may be empty:** `description`, all of `search_list`, `units`. An environment with a name
  and no units/search-list is a **valid, incomplete** environment (it is a Warning, not an Error — see
  Validation Spec) because the lifecycle allows incremental configuration.

### 2.3 Metadata (non-canonical)

`created_at` and `modified_at` timestamps **may** be stored as metadata but are **not part of the
definition** and **do not participate in round-trip equality or determinism** (Persistence Spec pins how).
They exist for user convenience only; nothing in P0 depends on them.

### 2.4 Future extension points (named, not populated)

These are the keys P1+ will add. P0 does **not** write them; it **preserves** them if a future file
contains them:

`compiler` (P2) · `coverage` (P2) · `execution` (P3) · `stub_decisions` (P1) · `user_code` (P4) ·
`test_suites` (reuse M10; P-later). The extension mechanism is *additive keys + preserve-unknown*, not
empty placeholders.

### 2.5 Illustrative serialized form (data, not code)

```json
{
  "object_kind": "cdi.test_environment",
  "schema_version": 1,
  "id": "b1e6...-uuid",
  "name": "queue_unit",
  "description": "",
  "search_list": {
    "source_dirs":  ["src", "port"],
    "include_dirs": ["include", "config"],
    "defines":      ["UNIT_TEST=1", "configUSE_TRACE_FACILITY"]
  },
  "units": [
    { "path": "src/queue.c", "role": "UUT" }
  ]
}
```

This is the **whole** P0 object. It is small, declarative, diffable, and contains **no derived or
generated data** — exactly the "source of truth" the architecture requires.

---

## 3. Integration Boundaries with the frozen engine (Task 5)

**Headline: in P0 the engine is not invoked at all.** P0 establishes the persisted object that will
*later* configure the engine; it does not parse, analyse, generate, or execute.

### 3.1 The rule, three ways

- The Environment **configures** the engine → *in the future*. In P0 it only **stores** the configuration
  (paths, defines, unit selection) in a shape the engine's existing contracts already accept.
- The Environment **never modifies engine internals** → P0 does not include, link, or call any engine
  subsystem. Zero engine files change.
- The Environment **never duplicates engine state** → P0 stores only **intent** (user-chosen paths and
  units). It stores **no** derived facts (no parsed symbols, no dependency graph, no closure, no external
  classification). Those remain owned by Analysis and are recomputed later, never persisted here.

### 3.2 Every interaction point (enumerated)

| Seam | Direction | Active in P0? | Contract used |
|---|---|---|---|
| `search_list` → Analysis input (search paths/defines) | Env → Engine | **No (inactive seam)** | matches the search-path/define inputs Analysis already consumes |
| `units[].path` → Analysis / Generation input (the UUT set) | Env → Engine | **No (inactive seam)** | matches the unit/UUT input the engine already consumes |
| Engine facts (dependency graph, symbols) → Env | Engine → Env | **No, and never persisted** | read at P1+ as *derived*, never stored as truth |
| Flat C ABI / `cdi_project` | — | **Not touched in P0** | — |

**INFERENCE.** The two "inactive seams" are the entire future coupling surface. P0's job is to shape the
persisted fields so that when P1+ activates these seams, the engine's existing input contracts accept them
unchanged — i.e. store `source_dirs`/`include_dirs`/`defines`/unit paths as the engine already expects,
without inventing engine-facing structures now.

### 3.3 Filesystem interaction (allowed, not engine interaction)

P0 may check path existence for **validation** (Validation Spec). Reading the filesystem for a warning is
not engine interaction and does not parse or analyse source. P0 does **not** open source files for content.

---

## 4. P0 Risks (Task 8)

Each risk: **Cause → Impact → Mitigation → Detection.** These are the P0-specific failure modes; they map
onto the general risks in *../architecture/Architecture Risks.md* where noted.

### R-P0-1 — Non-determinism in serialization (maps to general R6)
- **Cause.** Timestamps, hash-map key ordering, or platform line endings leak into the canonical bytes.
- **Impact.** Round-trip/diff break (F2); environments stop being cleanly diffable under SCM.
- **Mitigation.** Canonical serializer: fixed key order, ordered lists preserved, LF endings, UTF-8, no
  volatile metadata in canonical content (timestamps are non-canonical, §2.3).
- **Detection.** Determinism test: same model → byte-identical canonical content across two saves and two
  machines (Test Strategy T2).

### R-P0-2 — Generated/derived data leaking into persistence (maps to general R2)
- **Cause.** Convenience caching of resolved absolute paths, parsed symbols, or dependency facts into the
  file.
- **Impact.** The file stops being reproducible intent; stale facts drive later builds (F6).
- **Mitigation.** Schema is a **closed whitelist** of intent fields (§2.1). Anything derived is computed at
  use-time, never serialized.
- **Detection.** Schema-review checklist item + a test asserting the serialized key set ⊆ the P0 whitelist
  ∪ preserved-unknown (Test Strategy T7).

### R-P0-3 — Silent data loss on unknown fields (forward-compat break)
- **Cause.** Loader drops keys it doesn't recognise.
- **Impact.** A newer writer's fields vanish when an older-but-compatible reader saves (F3).
- **Mitigation.** **Preserve-unknown** policy: retain unknown keys on the model and write them back
  verbatim.
- **Detection.** Preservation test: load a file with an extra key, save, confirm the key survives byte-wise
  (Test Strategy T5).

### R-P0-4 — Partial/corrupt save on crash (maps to general R7 durability)
- **Cause.** Process/OS crash between opening the target file and finishing the write.
- **Impact.** The environment becomes unreadable/partial; user loses the definition (F4).
- **Mitigation.** Atomic save: write to a temp file in the same directory, flush, then atomic
  replace-rename; retain one backup of the prior good file (Persistence Spec §Atomic Save).
- **Detection.** Crash-simulation test: kill between temp-write and rename; assert original intact (Test
  Strategy T8).

### R-P0-5 — Path-normalization inconsistency (Windows)
- **Cause.** Case differences, `/` vs `\`, relative vs absolute produce false or missed duplicates.
- **Impact.** Duplicate-UUT detection wrong; nondeterministic ordering.
- **Mitigation.** One canonical normalization rule (Validation Spec §Path Normalization) applied before
  comparison; **store the user's original path**, compare on the normalized form.
- **Detection.** Normalization tests over case/slash/relative variants (Test Strategy T4).

### R-P0-6 — Scope creep into P1 (roles/stub decisions)
- **Cause.** Temptation to implement unit roles or stub state "while we're here."
- **Impact.** P0 bloats; the persistence boundary ships entangled with un-designed P1 semantics.
- **Mitigation.** P0 fixes `role = "UUT"` for all units; non-UUT role **values** from a future file are
  **preserved but not acted upon**; no stub fields are read or written.
- **Detection.** Scope-review checklist; a test that a file with `role:"StubbedDependent"` round-trips
  untouched without P0 interpreting it (Test Strategy T6).

### R-P0-7 — Identity coupled to name/path
- **Cause.** Using name or file path as the environment's identity.
- **Impact.** Rename/move loses identity; future cross-references break.
- **Mitigation.** Stable `id` (UUID) assigned at create, independent of name/path (§2.1).
- **Detection.** Rename/move test asserts `id` unchanged (Test Strategy T3, Lifecycle Modify).

### R-P0-8 — Overloading the fixture `Environment` subsystem (maps to general R4)
- **Cause.** Building P0 on top of `native/Environment`.
- **Impact.** God-object; the fixture service loses independent reasoning; architecture boundary eroded
  (F5).
- **Mitigation.** P0 in a **new** product module; **no dependency** on `native/Environment`.
- **Detection.** Build-dependency review; the P0 module's include/link graph excludes the fixture
  subsystem (Completion Checklist).

---

## 5. Conformance statement

This design adds a persisted product object and its lifecycle. It changes **no** engine subsystem, invokes
**no** analysis or generation, persists **only** intent, and keeps the persistence boundary exactly where
*Canonical Architecture.md* §5 places it. Anything not listed in §1.1 is out of P0 by construction.
