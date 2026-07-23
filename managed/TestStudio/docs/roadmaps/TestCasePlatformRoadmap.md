# Test Case Platform — Master Roadmap

Derived from the Test Case Platform Gap Analysis. This is the working document for turning
CanDoIt's generated tests from execution artifacts into durable, editable, first-class test cases.

**Rules for this document**

- One capability per work item. Unrelated capabilities are never merged.
- One capability at a time: Research → Design → Implement → Test → Document → Review → Complete.
- VectorCAST behaviour is stated with a **confidence level**. Where it is not verified, it is
  marked as such rather than asserted. We do not invent behaviour to justify a design.
- The existing architecture (`UI → EngineGateway → IEngineSession → Interop → Native Engine`) is
  the baseline. Redesign requires a stated technical reason, not a preference.

**Status legend:** `TODO` · `RESEARCH` · `DESIGN` · `IN PROGRESS` · `REVIEW` · `DONE` · `DEFERRED`

---

## Verified baseline (as of this document)

Confirmed by reading the source, not from memory:

| Component | State |
|---|---|
| `TestCase` | `id`, `name`, `cut`, `category`, `inputs[]`, `stubs[]`, `oracle`, `requirement_links[]`, `requirement_ids[]`, `justification`, `coverage`, `history[]`, `last_result`, `expected_call_order[]` |
| `InputValue` | `{ Kind kind; string target; string type_text; string value; }` — **flat scalar token** |
| `OracleSpec` | `Class{Automatic,StubDriven,UserRequired,Unknown}` × `Kind{None,Golden,User,Specification}`, `expected_return`, `expected_globals[]`, `user_expression`, `reason` |
| `ExecutionRecord` | `backend`, `timestamp`, `result`, `actual_return`, `detail`, `run_id`, `is_regression`, `metadata[]` |
| Schema | `kCurrentSchemaVersion = 3` (WI-01); additive evolution; v1 and v2 migration proven |
| Identity | **WI-01 DONE** — `stable_key` (content-derived) + `uid` (assigned on first manual edit, wins once set). `TestCase::identity()` returns the one to match by |
| Provenance | **WI-04 DONE** — `edited_fields[]` (sorted, unique, byte-stable). Per FIELD, not per record: correcting one expected value must not stop the generator improving the inputs |
| Ownership | **WI-02 DONE** — `origin` = Generated / Edited / Manual, defaulting to Generated so v2 documents stay regenerable. `TestCase::user_owned()` is the regeneration guard |
| Absent | *(foundational gaps closed: identity, ownership, provenance, enablement)* (verified by grep — all
matches were `coverage_enabled` / `rich_stubs_enabled` / comment text) |

---

## Ordering

The requested order is followed with **one justified change**.

**Problem with the requested order:** Edit Preservation (#4) and Regeneration Merge (#5) come
before any editable field (#13–#16). That means building and "validating" a merge policy when
nothing in the product can produce an edit. The tests would assert against synthetic edits, and the
first real edit would be the first real test — which is the pattern that produced the false-green
results earlier in this project.

**Change:** promote **one** editable field (expected return — the simplest, and the one whose
absence is most visible) to sit immediately after Origin. Preservation and merge then have real
edits to preserve.

| # | Capability | Category | Blocks |
|---|---|---|---|
| 1 | Stable Identity | C | everything below |
| 2 | Generated vs Manual (`origin`) | B | 3, 4, 5 |
| 3 | Editable Expected Return *(moved up)* | B | 4, 5 |
| 4 | Dirty Tracking | B | 5, 6 |
| 5 | Edit Preservation | B | 6 |
| 6 | Regeneration Merge | B | — |
| 7 | Test Case Editor Foundation | B | 8–17 |
| 8 | Parameter Tree | C | 9–13 |
| 9 | Struct Expansion | C | 12, 13 |
| 10 | Array Expansion | C | 13 |
| 11 | Union / Bitfield | C | — |
| 12 | Pointer Editing | C | 13 |
| 13 | Recursive Types | C | — |
| 14 | Editable Inputs (full) | B | — |
| 15 | Editable Globals | B | — |
| 16 | Editable Stub Behaviour | B | — |
| 17 | Disabled Tests | A | — |
| 18 | Test Duplication | A | — |
| 19 | Manual Test Creation | B | — |
| 20 | Baseline Comparison UI | A | — |
| 21 | Failure Details (expected vs actual) | A | — |
| 22 | Coverage Binding | B | — |
| 23 | Traceability UI | A | — |
| 24 | Test Metadata (tags, priority, risk) | A | — |
| 25 | Context Menu Completion | A | — |
| 26 | Import / Export | B | — |
| 27–31 | AI capabilities | — | **deliberately last** |

**Category A items (17, 18, 20, 21, 23, 24, 25) have no blockers** and can proceed in parallel with
foundational work. They are cheap, visible, and use data the model already holds.

---

# Work Items

## WI-01 — Stable Test Identity

**Status:** `DONE` · **Category:** C · **Complexity:** M · **Blocks:** everything

### Objective
Give every test case an identity that survives regeneration, reordering, insertion and deletion.

### Problem Statement
`builder.cpp` assigns `c.id = cases.size() + 1` and embeds that ordinal in the name
(`test_4_boundary__1`). Inserting or removing one test shifts every later id and name. **Verified
by experiment**, not assumed. Consequences: edits cannot be reattached after regeneration, history
cannot follow a test, and diffs are noise.

`import_golden` already works around this by matching on **inputs** rather than id/name — that
workaround is direct evidence of the defect.

### Current CanDoIt Implementation
Positional `int id`; name derived from it. `TestIdentity{source_unit, cut, name}` exists in
`BuildOrchestrator` and calls itself "frozen", but is built on `name` and inherits the problem.

### VectorCAST Behaviour
**Confidence: medium.** Test cases are addressed by name within a subprogram and survive
regeneration; scriptable `.tst` export implies a stable textual key. Exact collision and rename
semantics **not verified** — do not design against assumed detail.

### Research Notes
To confirm before design: does a rename break history? Are two tests with identical inputs allowed?
How is identity represented in `.tst`?

### Proposed Design
Two-part identity, additive to the schema:
- `stable_key` — content-derived for generated tests: hash of `(cut, sorted inputs, stub config)`.
  Reproducible, so regeneration yields the same key for the same test.
- `uid` — a GUID assigned on first manual edit or manual creation. Once present it wins, so an
  edited test's identity can never be invalidated by the engine changing its inputs.

`id` and `name` remain for display and for existing consumers; neither becomes authoritative.

### Architectural Impact
Additive fields; **semantics change** for anything keying on `id`. Not a redesign of structure, but
a redesign of meaning — every consumer must be audited.

### UI Impact
None initially. Enables duplication, rename, and history continuity later.

### Engine Impact
`builder.cpp` computes `stable_key`. `import_golden` can switch from input-matching to key-matching
(keep input-matching as fallback for v2 documents).

### Serialization Impact
Schema **v3**: `stable_key` (string), `uid` (string, optional). Additive — v2 documents load with
empty values and get keys computed on next generation.

### Dependencies
None. **This is the root of the graph.**

### Implementation Tasks
1. Add `stable_key` / `uid` to `TestCase`; serialize both.
2. Compute `stable_key` in `TestProjectBuilder::build` using the existing `core::Hasher`.
3. Bump `kCurrentSchemaVersion` to 3; migration leaves fields empty.
4. Audit every `id` consumer; document which are display-only.

### Validation Tasks
- Same source → same `stable_key` across runs (determinism).
- Insert a test → existing keys unchanged.
- Reorder cases → keys unchanged.
- v2 document loads, gains keys on regeneration, round-trips.
- Full native + managed regression green.

---

## WI-02 — Generated vs Manual (`origin`)

**Status:** `DONE` · **Category:** B · **Complexity:** S · **Depends on:** WI-01

### Objective
Distinguish engine-generated tests from user-authored and user-edited ones.

### Problem Statement
No `origin` field exists (verified). Without it, regeneration cannot know what it may overwrite.

### VectorCAST Behaviour
**Confidence: medium.** Generated and manually-created tests coexist in one tree; generated tests
can be regenerated while manual ones persist. Exact visual distinction **not verified**.

### Proposed Design
`enum class Origin : uint8_t { Generated, Edited, Manual }` on `TestCase`.
- `Generated` — engine owns it entirely; regeneration replaces freely.
- `Edited` — generated then modified; regeneration must not silently discard user fields.
- `Manual` — user-created; the engine never touches it.

Transition `Generated → Edited` happens on the first accepted edit, never automatically.

### Architectural Impact
Additive enum. No redesign.

### UI Impact
Tree/list badge or icon variation. No new surface.

### Serialization Impact
Schema v3 (same bump as WI-01): `origin` with default `Generated`, so v2 documents load correctly.

### Implementation Tasks
1. Add `Origin` to `TestCase`; serialize with default.
2. Builder sets `Generated`.
3. Display mapping in `TestDisplay` (engineer vocabulary, not enum names).

### Validation Tasks
- v2 document loads as `Generated`.
- Round-trip preserves origin.
- Regression green.

---

## WI-03 — Editable Expected Return *(promoted)*

**Status:** `DONE` (engine + ABI; minimal UI still outstanding) · **Category:** B · **Complexity:** M · **Depends on:** WI-01, WI-02

### Objective
Let a user set the expected return value of a test, making it a correctness oracle rather than a
recorded baseline.

### Problem Statement
`OracleSpec.has_expected_return` / `expected_return` / `user_expression` all exist and persist.
`OracleEngine::set_user_return` exists. **`user_expression` is never rendered** — it is stored,
serialized, and scored by `SelectionEngine`, but the renderer never emits it. A user-authored
assertion would be silently ignored. This is a live defect, not just a gap.

### VectorCAST Behaviour
**Confidence: high** that expected values are directly editable per parameter and return.
**Confidence: low** on the expression grammar for complex expectations.

### Proposed Design
Smallest viable edit path: gateway API to set an expected return on one test, marking it
`OracleKind::User` and `Origin::Edited`. Fix the renderer to emit `user_expression` when present.

### Architectural Impact
None — extends the existing gateway pattern (`RunTestsAsync` shape).

### Engine Impact
New facade + additive ABI entry (`cdi_project_set_expected_return`). Renderer emits
`user_expression`.

### Serialization Impact
None — fields already persist.

### Implementation Tasks
1. Renderer: emit `user_expression` as an assertion (closes the dead-field defect).
2. Facade + additive ABI entry; managed interop binding; gateway method.
3. Minimal UI: edit expected return on the selected test.

### Validation Tasks
- Set an expected value that is **wrong** → test fails. (Proves the oracle is real; the
  `cdi_assert(1, "executed")` history makes this non-negotiable.)
- Set the correct value → passes.
- `user_expression` round-trips and is emitted.
- Origin becomes `Edited`.

---

## WI-04 — Dirty Tracking

**Status:** `DONE` · **Category:** B · **Complexity:** M · **Depends on:** WI-03

### Objective
Record which fields a user changed, so regeneration knows what it must not overwrite.

### Proposed Design
Per-field provenance: a set of edited field paths on `TestCase`
(e.g. `oracle.expected_return`, `inputs[speed]`). Field-level, not whole-record — a user editing an
expected value should still receive improved inputs from a better generator.

### Serialization Impact
Schema v3: `edited_fields[]` (string list). Additive.

### Validation Tasks
- Edit one field → only that path is marked.
- Round-trip preserves marks.

---

## WI-05 — Edit Preservation

**Status:** `DONE` (engine; not yet invoked from the regeneration path) · **Category:** B · **Complexity:** M · **Depends on:** WI-04

### Objective
Regeneration must not destroy user edits.

### Proposed Design
On regeneration, match by `stable_key`/`uid`; for matched tests, engine values apply only to
**unedited** fields. `Manual` tests are never touched.

### Validation Tasks
- Edit expected value → regenerate → **edit survives**, inputs refresh.
- Manual test survives regeneration untouched.
- Deleted-from-source function → its generated tests disappear, manual ones flagged orphaned.

### Outcome

`testmodel::preserve_edits(regenerated, previous)` in `TestModel/src/preservation.cpp`.

Rules, deliberately narrow:
- a field the user EDITED is preserved; everything else takes the engine's new value, so an edit is
  never a decision to stop receiving generator improvements
- a MANUAL case is carried across untouched — the engine will never regenerate what it did not author
- a manual case whose CUT no longer exists is KEPT and **counted as orphaned**. Deleting it would
  destroy user work because someone renamed a function; keeping it silently would leave a test that
  can never compile

Fields are carried **individually**, never by copying the oracle wholesale — that would drag the
previous run's expected globals and classification along with the one value the user actually set.

An unrecognised field path is re-marked rather than dropped, so a future version that understands it
still sees the edit.

**Known limit, reported rather than hidden:** an edited case whose content key MOVED (the engine
changed its inputs) cannot be matched and is counted in `unmatched_edits`. Reattaching it is a
genuine 3-way merge — WI-06 — and this code does not guess at it.

**Not yet wired into `generate_tests`.** The function is complete and tested; making regeneration
call it changes observable behaviour and wants its own review.

---

## WI-06 — Regeneration Merge (3-way)

**Status:** `TODO` · **Category:** B · **Complexity:** M · **Depends on:** WI-05

### Objective
Handle genuine conflicts: engine and user both changed the same field.

### Proposed Design
Three-way merge (base = last generated value, ours = user edit, theirs = new generation).
**Conflicts are reported, never silently resolved** — silent resolution in a certification tool is
how wrong evidence gets produced.

### Validation Tasks
- Non-conflicting change merges cleanly.
- Conflicting change surfaces a conflict, and the user's value is retained until resolved.

---

## WI-07 — Test Case Editor Foundation

**Status:** `DONE` · **Category:** B · **Complexity:** M · **Depends on:** WI-03

### Delivered
`TestEditorDocumentViewModel` + `TestEditorDocumentFactory` + the `Doc.TestEditor` template,
replacing the placeholder that owned `DocumentKind.TestEditor`. Double-click in the Test Explorer
opens it (via `INavigationService`, never directly — Commandment 3).

**Scoped to a FUNCTION, not a test case**, matching VectorCAST, where cases live under the
subprogram they exercise — and matching what `DocumentKey.TestEditor` already documented ("one
editor per function, never per test case"). Per-case keying would open fourteen tabs for a function
with fourteen boundary tests.

Layout follows VectorCAST's: cases on the left, the selected case's **Input values / Expected
values / Stub behaviour** on the right, plus ownership, expectation provenance and *why this test
exists* — all data the engine already generated and the UI simply never showed.

Selection is re-established by `stable_key` after regeneration, never by index: inserting a case
would otherwise move the user to a different test silently.

**WI-07-D1 (resolved).** The first cut rendered three separate lists (Input / Expected / Stub).
Corrected to ONE four-column grid — `Parameter | Type | Input Values | Expected Values` — with Input
and Expected on the same row, matching VectorCAST. A parameter driven but not checked is now visibly
an empty Expected cell beside a filled Input cell; set cells are tinted green (`state.success.tint`)
so "is set" reads at a glance and empty is never mistaken for zero. Rows are flattened with a Depth
indent, so the same template renders any nesting once WI-08 adds struct/array/pointer children.

Controls are TYPE-DRIVEN from the engine's `ParamRole` + recommended values (joined from the test
plan at projection time), never by parsing the type string in the UI: an enum exposes a closed value
set, an int's boundary values are suggestions. WI-08 makes the rows a real tree once `InputValue`
can express structs, arrays and pointers.

### Prerequisite discovered while starting this item (ABI minor 22)

The editor cannot show what it cannot obtain. `TestDisplay.Ownership()` and its three sentences
("Edited - your changes are preserved when regenerated") existed and were **unreachable**: the
engine knew each case's origin, `cdi_test_info` had no field for it, and `TestCaseRef` had nowhere
to put it. Same for `enabled` (WI-17) and `stable_key` (WI-01). Three shipped engine features were
invisible above the ABI.

`cdi_test_info` therefore gained `origin`, `enabled`, `stable_key`, `uid` — append-only, minor 22.

**A latent D-06 defect had to be fixed first.** `cdi_project_get_test` memset and wrote
`sizeof(cdi_test_info)` — the ENGINE's size — into a caller-owned buffer, ignoring the caller's
declared `size`. Harmless only while the struct never grew; appending these fields would have turned
it into a buffer overrun of any caller compiled against minor 21. Now bounded by the caller's size,
with a canary test that fails loudly (verified by falsification) if that regresses.

**And the managed reader had the inverse bug**: it passed `new TestInfoNative()` with `Size = 0`,
which the engine correctly reads as a pre-minor-22 caller. The new fields would never have been
written, and `Enabled` would have arrived as `false` — rendering **every test as switched off**.
The reader now declares its size.

### Objective
Open a test case in the main editor area, as a document.

### VectorCAST Behaviour
**Confidence: medium-high.** Test cases open in the main MDI/editor area rather than a separate
window.

### Proposed Design — reuse assessment (explicitly requested)
**Yes, reuse.** The infrastructure already exists:
- `IDocument` / `DocumentKey` with a `DocumentKind` enum that **already contains `TestEditor`**
- `DocumentManager`, `INavigationService` (Commandment 3: only navigation opens documents)
- `PaneContentTemplateSelector` — currently maps `DocumentKind.TestEditor` to the *placeholder*

So the work is: a `TestEditorDocumentViewModel` + a real template replacing the placeholder. **No
new UI framework.** Creating a separate one would duplicate docking, activation and session
persistence for no gain.

### Implementation Tasks
1. `TestEditorDocumentViewModel` bound to a test's `stable_key`.
2. Template replacing the placeholder for `DocumentKind.TestEditor`.
3. Open on double-click / Enter from the Explorer and Test Explorer.

### Validation Tasks
- Opening a test opens a document, not a dialog.
- Session persistence restores open test editors.
- Closing/reopening preserves state.

---

## WI-08 — Parameter Tree

**Status:** `TODO` · **Category:** C · **Complexity:** L · **Depends on:** WI-07

### Objective
Replace the flat input list with a hierarchical parameter tree.

### Problem Statement
`InputValue.value` is a **scalar string token**. A struct needs named members, an array indexed
elements, a union a discriminator, a bitfield a width, a pointer a target. **No additive field on a
flat record can express a tree.** This is the one place extension is genuinely insufficient.

### Architectural Impact — REDESIGN, with reason
Affected: `InputValue`, `builder.cpp`, `renderer.cpp`, `serialization.cpp`, `StrategyEngine`.
The *shape* is wrong, not the field set.

### Proposed Design
`ValueNode`: `{ name, type_text, kind(Scalar|Struct|Array|Union|Pointer|Enum|Bitfield), value?,
children[], discriminator?, bit_width? }`. `InputValue` gains an optional `ValueNode root`;
`value` remains for scalars so v2 documents keep working and the renderer keeps its current path.

### Serialization Impact
Schema v3+: nested node arrays. Additive but **substantially larger** than previous bumps.

### Risk
Highest-risk item in the roadmap. Touches four frozen, proven subsystems together.
**Mitigation: spike on one struct-typed CUT before committing to a milestone size.** My complexity
estimate here is the one most likely to be wrong.

---

## WI-09 … WI-13 — Type Support

Each depends on WI-08 and follows the same template.

| WI | Capability | Complexity | Key design question |
|---|---|---|---|
| 09 | Struct Expansion | L | member-wise editing; nested depth limit |
| 10 | Array Expansion | L | fixed vs flexible length; element defaults; large-array UX |
| 11 | Union / Bitfield | M | which member is active; bit widths and signedness |
| 12 | Pointer Editing | L | NULL / valid / **constructed object graph** — this is where `uxListRemove`'s UB-pass lives |
| 13 | Recursive Types | M | cycle detection and depth limiting |

**WI-12 note:** we have direct evidence this matters — `uxListRemove` reports 3/3 pass while writing
through an uninitialised `ListItem_t`. Passing is not support. Pointer editing plus FB2 object
relationships is the real fix.

---

## WI-14 … WI-16 — Editable Inputs / Globals / Stub Behaviour

**Category:** B · **Depends on:** WI-08 (inputs), WI-03 (pattern)

`StubConfig` is already rich — `return_sequence`, `arg_rules`, `min_calls`/`max_calls`,
`expected_call_order` — and all of it persists and is enforced at runtime (proven by M5 integration
tests). **The model is ahead of the UI here; this is an editor, not new engine capability.**

Known gap: no **output parameters** (writing through a pointer argument). That is engine work, not
editor work, and is tracked separately.

---

## WI-17 … WI-25 — Unblocked Category A/B Items

These need no foundational work and can run in parallel.

| WI | Capability | Cat | Notes |
|---|---|---|---|
| 17 | Disabled Tests | A | **DONE** — `enabled` bool; the driver emits `CDI_RESULT <name> SKIPPED` and excludes it from the pass total. `ExecutionRecord::Result::Skipped` added so a skip is never recorded as a fail (which would make disabling a test look like breaking it) nor as a pass (which would manufacture assurance from a check that never ran) |
| 18 | Test Duplication | A | **DONE** — `duplicate_case` in `TestModel/authoring`. `Origin::Manual` + fresh `uid` minted from the (unique) NAME, not the content key: two duplicates of one case are byte-identical and a content-derived id would silently merge them. History/coverage NOT carried — an inherited pass is evidence attributed to a test that never ran |
| 19 | Manual Test Creation | B | needs the editor (WI-07) |
| 20 | Baseline Comparison UI | A | `ExecutionRecord.actual_return` already stored — surfacing only |
| 21 | Failure Details | A | expected vs actual side by side; data exists |
| 22 | Coverage Binding | B | `CoverageMeta` is a deliberate placeholder; populate it |
| 23 | Traceability UI | A | `requirement_ids` + M16 registry already shipped |
| 24 | Test Metadata | A | additive tags/priority/risk |
| 25 | Context Menu Completion | A | 3 of ~30 operations exist |
| 26 | Import / Export | B | `save_tests` exists; import missing |

---

## WI-27 … WI-31 — AI Capabilities (deliberately last)

`DEFERRED` by project decision. Build the professional platform first.

Worth recording now: **the data these need already exists.** `justification` (why a test exists),
`oracle_reason` (why the oracle was classified as it was), and `ExecutionRecord.detail` are all
populated and persisted today — currently unused by the UI. "Explain this test" is closer to a
presentation feature than an AI feature, and WI-23/WI-21 may deliver most of its value without any
model involved.

Items: Explain Test · Explain Failure · Suggest Additional Tests · Suggest Boundary Tests ·
Suggest Negative Tests.

---

## WI-32 … WI-37 — Generation-quality items (discovered by Phase 0 validation)

These were not designed up front. Each came from validating the generator against a real function
and finding a *specific* deficiency — see
[TestGenerationValidation.md](../validation/TestGenerationValidation.md).

| WI | Problem | Root cause | Status |
|---|---|---|---|
| ~~**WI-32**~~ | ~~Boundary values not derived from `ptr->member` predicates~~ | ~~No member-access analysis~~ | **CLOSED — the defect does not exist.** See below |
| **WI-33** | Null strategy ignores whether a guard exists | Three-category guard model (none / returning / halting) approved | Open — approved, not started |
| **WI-35** | Predicates on a *local copy* of a parameter report as non-drivable. `T * const local = param;` is pervasive in FreeRTOS | Missing copy/alias propagation | **FIXED** — const-alias propagation; VAL-01 and VAL-02 both now drivable |
| **WI-36** | `configASSERT` scaffolding analysed as functional logic; yields a loop requirement for `for(;;)` | Missing guard recognition | **FIXED** — structural halting-guard detection; 17/17 defensive branches and loops identified on timers.c |
| **WI-37** | A cast around a constant suppressed the boundary requirement **entirely and silently** | `extract_int_const` had no `ExprKind::Cast` case | **FIXED** |
| **WI-38** | **Include path is INFERRED, not configured.** Every directory containing a header becomes a search dir, so which `FreeRTOSConfig.h` wins is decided by alphabetical order. The tool reported 2 functions that do not exist in the user's build. | No build-configuration model; `WorkspaceLayout.Derive` infers | **Partly fixed** — CLI and `WorkspaceLayout` both take an explicit path and announce inference. Remaining: implement P2 and read `SearchList` from a `TestEnvironment` |
| **WI-39** | Block-scope `static` variables are not tracked as globals, so functions with hidden cross-call state (`prvSampleTimeNow`/`xLastTime`) look pure and their tests are order-dependent | `reads_globals` is file-scope only, by design | **FIXED** — storage duration, not scope, decides. 9/9 static-storage objects found; the oracle now states the carried-state hazard instead of claiming determinism |
| **WI-40** | `switch` generates one test per **label** (9) instead of per distinct **outcome** (5). Correct coverage, 2× the tests. | Fall-through case grouping not detected | **FIXED** — 9 labels → 5 outcomes; grouped labels disclosed in the rationale |
| **WI-41** | `Decl` spans are a **single token**: the plan's source slice is 1 byte for every function, and the reported line anchors to the opening brace rather than the signature | `Parser::new_decl` never extends the span | Open — frontend is frozen; this is the measured corpus defect that justifies reopening |
| **WI-42** | Bitmask parameters get range extremes `{0, MIN, MAX}` instead of bit **combinations**, so `(a & b)` logic is never actually exercised — the branch is covered while the logic it guards is not. | Value strategy is range-based; no combinational model for masks | **FIXED** — mask predicates now request none/one-bit/exact/superset |

| **WI-43** | A relational boundary against a **drivable non-constant** operand is not derived: `xTriggerLevel < pxStreamBuffer->xLength` yields only a generic branch requirement, though both sides are now drivable | Boundary values come only from constants | Open — the last remaining gap from VAL-02 |

### Remaining open items, and why each is still open

| WI | Why not fixed in this pass |
|---|---|
| **WI-38** — include path is inferred, not configured | The CLI half is fixed. The product half needs a **build-configuration model the user can see and edit**, plus persistence and UI. That is a feature, not a patch, and it is the **highest-priority remaining item**: every other measurement is only meaningful once the configuration is chosen rather than guessed. |
| **WI-39** — block-scope statics untracked | Needs a design decision, not a patch. `reads_globals` is documented as file-scope-only; widening it changes the meaning of a field many consumers read. The sharp consequence is recorded: `prvSampleTimeNow` is reported *deterministic* when it is not, so a golden baseline recorded on call 1 fails on call 2. |
| **WI-41** — single-token `Decl` spans | The frontend is **frozen**. This is now the measured corpus defect that meets the stated bar for reopening it, but unfreezing is a decision to be taken deliberately, not as a side effect of a validation pass. |
| **WI-43** — relational boundary vs non-constant | Newly found; needs the value model to express "relative to another driven input". |

### WI-32 is CLOSED — it was never real

`prvCopyDataToQueue` produces `[boundary] 'pxQueue->uxItemSize == 0'` with
**`target: pxQueue->uxItemSize`** and a null-check with `target: pxQueue->pcHead`. Member-path
boundaries are derived **and drivable**. The capability WI-32 asked for already exists.

It was raised twice, from VAL-01 and VAL-02, and marked "the single highest-value generation fix".
Both diagnoses were wrong in the same way:

| Symptom | Blamed on | Actually |
|---|---|---|
| VAL-01: `pxNewListItem->xItemValue == portMAX_DELAY` produced nothing | WI-32 | **WI-37** (`portMAX_DELAY` is a cast-wrapped constant) — now fixed, the requirement appears |
| VAL-01: still not drivable | WI-32 | **WI-35** — `list.c:143` copies the member to a local; the predicate tests the copy |
| VAL-02: `xTriggerLevel < pxStreamBuffer->xLength` missed | WI-32 | **WI-35** — `stream_buffer.c:732` copies the handle to a local |

**WI-35 is now the single highest-value generation fix**, and it always was. Effort was queued
behind WI-08 for a capability that already worked.

**The pattern worth naming:** a missing requirement was *explained* rather than *reproduced*, twice.
An explanation that fits the evidence is not a root cause; only a reproduction is. Both times, one
controlled probe would have settled it in minutes.

### WI-38 — the one to fix next

A certification tool must state **exactly which configuration it tested**. Today the answer is
"whichever config header sorted first alphabetically," and the user is never told. This outranks
every generation-quality item: wrong-configuration test results are not lower quality, they are
**about different code**.

Found by [GT-timers.md](../validation/groundtruth/GT-timers.md) §8. The CLI half is fixed (explicit
`-I` wins; inference is announced). The product half — `WorkspaceLayout.Derive` — is unchanged and
needs a real build-configuration model the user can see and edit.

### WI-37 — closed

`case ExprKind::Cast: return extract_int_const(e->a, out);` in
[strategy_engine.cpp:208](../../../../native/Strategy/src/strategy_engine.cpp#L208).

Small fix, disproportionate reach: `( size_t ) 0` / `( TickType_t ) 0` are idiomatic MISRA-style
embedded C, so the omission suppressed boundaries corpus-wide with no diagnostic. Verified against
a controlled probe *and* real FreeRTOS (`xStreamBufferSetTriggerLevel` gained a drivable
`xTriggerLevel` boundary; 9/9 generated tests pass). Regression test falsified before being
trusted. Native suite 4381 / 0.

**The transferable lesson**, worth more than the fix: the defect was a *silent* false negative —
a requirement that was never produced. Nothing failed, so nothing flagged it. Assertions that a
requirement is **absent** are outside what the suite checks, which is why the same class of bug may
still be present elsewhere in the strategies.

---

## Standing risks

1. **Manual UI verification is unavailable to the agent.** Every UI item needs a human to confirm
   rendering and interaction. Do not accept "compile + unit tests" as UI validation.
2. ~~**Test-suite flakiness under parallel load.**~~ **RESOLVED — and the recorded hypothesis was
   wrong.** It was not xUnit parallelism or process-global engine statics. It was a shutdown race
   in `EngineGateway`, in *production* code:

   `Dispose()` called `_thread.Join(5s)` and then `_queue.Dispose()` **unconditionally**. Five
   seconds is routinely exceeded by a real engine call, so on timeout the queue was torn down while
   the engine thread was still parked in `GetConsumingEnumerable()`. The resulting
   `ObjectDisposedException` surfaced on a thread with no caller — unhandled, killing the host
   process. The existing `try/catch` around `request()` could not catch it: it came from the
   *enumerator*, not from a request.

   Fixed on both sides: dispose the queue only if the thread actually exited (removes the cause),
   and catch `ObjectDisposedException` around the consuming loop (honours `Run()`'s stated
   intent that nothing can kill the thread). Verified by 3 consecutive suite runs, exit 0,
   **243/243** each — previously the reported *count itself* varied (242 vs 243) because the host
   died partway through reporting, while the summary still read "Passed! Failed: 0".

   **Two lessons worth keeping.** First, "flaky tests" was a misdiagnosis of a genuine
   application-shutdown crash; the suite was reporting a real defect and it was written off as
   test infrastructure. Second, a green summary line alongside a non-zero exit code was the only
   visible signal — **check exit codes, not just the summary text.**
3. **Schema growth.** WI-01/02/04 share one v3 bump; WI-08 needs another. Batch them to limit
   migration surface.
4. **Estimates.** WI-08 is the least trustworthy estimate here. Spike first.
