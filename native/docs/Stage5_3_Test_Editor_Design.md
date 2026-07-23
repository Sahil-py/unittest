# Stage 5.3 — Test Editor & Rich Stub Design

Design of the primary authoring surface, validated field-by-field against the **actual shipped model** in
`TestModel/include/testmodel/test_case.h` (read, not recalled).

**Design only. No implementation.**

**Verdict: Test Editor Approved for WPF Implementation** — see §17. Three model decisions are carried as
separately-scoped items; the editor degrades cleanly if any is rejected.

---

## 0. Model verification — what is actually shipped

Read from `test_case.h` before designing. Five findings changed the design:

| # | Finding | Consequence |
|---|---|---|
| **M-1** | `InputValue.value` is a **`std::string` C value token** (`"99"`, `"RED"`, `"NULL"`), and `InputValue::Kind` is `{Parameter, **Global**}` | Enums, pointers and globals-as-inputs are **supported today**. Global *inputs* are not a future feature. |
| **M-2** | `OracleSpec.expected_return` is **`long long`**; `expected_globals` is `vector<pair<string, long long>>`; `ExecutionRecord.actual_return` is **`long long`** | **The model cannot express a floating-point expected value at all.** This is bigger than tolerance — see §7. |
| **M-3** | Every rich-stub field is integer-typed: `return_value`, `return_sequence`, `ArgRule{arg_index, arg_value, return_value}` — all `long long`/`int` | Sequences and argument rules **can only be offered for integer-returning stubs**. The editor must gate on return type. |
| **M-4** | **Two overlapping call-count mechanisms:** `expect_called` + `expected_call_count` (M11, exact) *and* `has_min_calls`/`has_max_calls` (M5, range) | The UI must present **one** concept, not two. See §3.4. |
| **M-5** | `TestCase.category` (single string, e.g. `"boundary"`) already exists; `justification` (M14) exists; `requirement_links` **and** `requirement_ids` both exist | Tags overlap `category`; "Notes" overlaps `justification`. Don't add parallel concepts — see §8, §1. |

Also confirmed shipped and therefore **must be exposed**: `expected_globals`, `requirement_ids`,
`expected_call_order`, `OracleSpec.reason`, `justification`.

Also present but **deliberately not exposed**: `OracleSpec.user_expression` — a free-text C assertion. It is
how M11 stores `UserRequired` oracles. Surfacing it as an editable field would reintroduce exactly the
code-authoring this product rejects. It is displayed **read-only** when populated, never edited. (§10)

---

## 1. Test Editor information architecture

| Belongs in the **Editor** (authored data) | Belongs in **Properties** (derived / identity) | Belongs in **Viewers** |
|---|---|---|
| Inputs (parameters + globals) | Test name, CUT, unit, id | Source Viewer — the CUT |
| Expected (return, globals) | Last result, duration, timestamp | Generated Code Viewer — harness/stubs |
| Stub Behaviour | Environment statistics (links to History) | Diff Viewer — expected vs actual |
| Call Order | Oracle classification + `reason` (read-only) | |
| Requirements | Category *(read-only mirror)* | |
| Rationale (`justification`) | | |
| Validation | | |

**Section order is fixed** and follows the authoring sequence, so the editor reads top-to-bottom as the work
is done:

```
Header  →  Validation  →  Inputs  →  Stub Behaviour  →  Call Order  →  Expected  →  Requirements  →  Rationale
```

Stubs precede Expected deliberately: stub returns often *determine* the expected result, so configuring them
first is the natural order. Sections are collapsible; collapse state persists per user.

---

## 2. Test authoring workflow

| Step | Surface | Cost |
|---|---|---|
| Open function | Explorer / `Ctrl+T` | 1 action |
| Review source | Source Viewer, already docked right, scrolled to the CUT | 0 — it is already there |
| Create test | `Ctrl+N` (or `Ctrl+D` to duplicate — the real pattern for boundary sets) | 1 keystroke |
| Enter inputs | Inputs rows pre-populated from the CUT signature, empty values focused | type + `Tab` |
| Configure stubs | Stub rows pre-populated from the unit's stubbed callees | type value in collapsed row |
| Enter expected | Expected section | type + `Tab` |
| Validate | Continuous — inline, no action | 0 |
| Run | `F5` | 1 keystroke |
| Review / adjust | Failure banner in-place, `F8` for next failure | 0–1 |

**Pre-population is the core efficiency claim:** the semantic model already knows the CUT's parameters and
the unit's stubbed callees, so a new test opens with every row present and only *values* missing. The user
fills blanks rather than constructing structure.

---

## 3. Rich stub behaviour design

The primary design task. All six shipped capabilities are exposed, none through a modal or nested window.

### 3.1 The governing principle — collapsed ≠ hidden

A collapsed row renders a **faithful one-line summary of everything configured**. The user never expands to
*discover* what is set; they expand only to *change* it. This is what makes progressive disclosure honest
rather than concealing.

```
ReadSensor()      returns 25                                                    ⌄
GetFuelTrim()     returns 25 → 30 → 35 · at most 3 calls                        ⌄
ApplyDerate()     by argument (2 rules) · at least 1 call                       ⌄
ext_init()        not configured                                            ⚠  ⌄
```

### 3.2 Collapsed state — the common case

One line: function, verb, value. Typing a number into the value cell is the entire interaction for the ~90%
case. No expansion, no dialog, no mode.

### 3.3 Expanded state

```
▾ GetFuelTrim()                                    int GetFuelTrim(int rpm)
  ┌────────────────────────────────────────────────────────────────────────┐
  │ Returns   (•) Value        │ 25          │                             │
  │           ( ) Sequence     │ 25 → 30 → 35 │  [+]                       │
  │           ( ) By argument  │ 2 rules                                   │
  │           ( ) Call real function            ⓘ not available in V1      │
  ├────────────────────────────────────────────────────────────────────────┤
  │ Calls     Expected:  ( ) any  ( ) exactly ▁▁  (•) between ▁1▁ and ▁3▁  │
  └────────────────────────────────────────────────────────────────────────┘
```

The four return modes are **mutually exclusive** — which matches the model, where a sequence, a rule set and
a fixed value are distinct renderings. Radio buttons make that exclusivity visible; a property grid would not.

**By argument**, expanded:

```
  │ ( • ) By argument                                                       │
  │        when  rpm  ==  0     →  returns  0                          [×]  │
  │        when  rpm  ==  6000  →  returns  99                         [×]  │
  │        otherwise            →  returns  25                             │
  │        [+ Add rule]                                                     │
```

Two decisions here:
- **Parameter *names*, not indices.** The model stores `arg_index`, but the semantic layer knows the stub's
  signature, so the editor shows `rpm` and stores `0`. Users reason about names; indices are an
  implementation detail that should never surface.
- **"otherwise" is `return_value`.** The fallback for non-matching arguments is the existing scalar field,
  presented as the last row of the rule set rather than a separate control. One concept, one place.

### 3.4 Call counts — unifying M-4

The model has two mechanisms (`expect_called`/`expected_call_count`, and `has_min_calls`/`has_max_calls`).
The editor presents **one** control with four states, and maps to storage:

| UI state | Stored as |
|---|---|
| any *(default)* | all flags false |
| exactly *n* | `expect_called = true`, `expected_call_count = n` |
| at least *n* | `has_min_calls = true, min_calls = n` |
| between *n* and *m* | `has_min_calls`, `has_max_calls` |
| never called | `has_max_calls = true, max_calls = 0` *(the model's documented encoding)* |

Exposing two overlapping concepts would be a UI defect inherited from model history. One control, one mental
model.

### 3.5 Type gating (M-3)

Sequences, argument rules and fixed returns are **integer-valued in the model**. For a stub whose return type
is not integer-compatible, those modes are **not offered**, and the row states why:

```
GetCalibration()   returns struct Cal — value-based stubbing unavailable   ⓘ
```

This is the honest alternative to offering a control that will silently truncate. It is also a genuine
product gap worth recording (§15).

### 3.6 Call order — a test-level section, not a stub property

`expected_call_order` lives on `TestCase`, not `StubConfig` — it is a **cross-stub** ordering. It therefore
gets its own section and must not be crammed into a stub row:

```
▾ CALL ORDER                                                    ☐ Enforce order
     1.  ext_init                                                    ↑ ↓  [×]
     2.  ReadSensor                                                  ↑ ↓  [×]
     3.  GetFuelTrim                                                 ↑ ↓  [×]
     [+ Add stub to order]        Only stubs configured in this test are listed.
```

Unchecked ⇒ empty vector ⇒ byte-identical rendering, per the M5 contract. Reorder via drag or `Alt+↑/↓`.

---

## 4. Progressive disclosure strategy

| Concern | Resolution |
|---|---|
| **Collapsed state** | One line, always a complete summary (§3.1) |
| **Expanded state** | Inline, in place, pushing content down — never a popup, never a modal, never a nested window |
| **Discoverability of unused options** | Three independent paths: the always-visible chevron; the Command Palette (`Stub: Use return sequence`); and a first-run inline hint on the first stub a user configures |
| **Discoverability of *used* options** | Guaranteed by §3.1 — configuration is always visible in the summary |
| **Validation** | Surfaces at the row level even when collapsed (⚠ glyph in the summary), so collapsing can never hide a problem |
| **Density cost** | Collapsed rows are 22px; a 12-stub unit fits in one screen without scrolling |

**Rejected alternatives:** a property grid (buries structure in an undifferentiated key/value list and hides
mutual exclusivity); a stub configuration dialog (breaks flow, and Stage 5 forbids recurring modals); tabs
per mode (hides that modes are exclusive).

---

## 5. Input editing design

`InputValue{kind, target, type_text, value}` — value is a **C value token string** (M-1), which makes the
editor type-*aware* rather than type-*restricted*.

```
▾ INPUTS                                                    Parameters (3) · Globals (1)
  ┌──────────────┬──────────────────┬─────────────────────────┬──────────────────────┐
  │ Target       │ Type             │ Value                   │                      │
  ├──────────────┼──────────────────┼─────────────────────────┼──────────────────────┤
  │ rpm          │ int              │ 4500                    │                      │
  │ tps          │ int              │ 80                      │                      │
  │ mode         │ enum DriveMode   │ ECO ▾                   │  ← enumerator picker │
  │ ▾ cfg        │ struct Config    │                         │                      │
  │     .gain    │ int              │ 12                      │                      │
  │     .limit   │ int              │ 250                     │                      │
  │ ▾ samples    │ int[4]           │                         │  [Fill…]             │
  │     [0]      │ int              │ 10                      │                      │
  │     [1..3]   │ int              │ 0                       │  ← collapsed run     │
  │ ⊕ g_state    │ int  (global)    │ 1                       │  ← Kind::Global      │
  └──────────────┴──────────────────┴─────────────────────────┴──────────────────────┘
```

| Type | Editing |
|---|---|
| Primitive | Inline text, mono, validated against the C type |
| Enum | Dropdown of enumerators from the semantic model; stores the enumerator token (`"ECO"`) |
| String | Inline, displayed quoted |
| Pointer | `NULL`, or a named buffer declared in the test |
| Array | Expandable; identical consecutive values collapse to a range row; `Fill…` sets all |
| Struct | Expandable, recursive member rows |
| Global | Same grid, `⊕` glyph, grouped after parameters |

Parameters are pre-populated from the CUT signature. Globals are added explicitly (they are opt-in state).

---

## 6. Expected value design

Backed by `OracleSpec`:

```
▾ EXPECTED
  ┌──────────────────┬──────────────────┬──────────────────────────────────────┐
  │ Return           │ int              │ 120                                  │
  │ ⊕ g_torque       │ int (global)     │ 250                                  │
  │ [+ Add expected global]                                                    │
  ├────────────────────────────────────────────────────────────────────────────┤
  │ Oracle  Automatic — derived from stub returns          ⓘ (read-only)      │
  └────────────────────────────────────────────────────────────────────────────┘
```

- **Return** ⇒ `has_expected_return` + `expected_return`. One row, implicit `==`.
- **Expected globals** ⇒ `expected_globals`. **Shipped today** and currently unexposed — this section closes
  that gap.
- **Oracle classification + reason** ⇒ read-only. It explains *why* the tool believes this expectation is
  trustworthy, which is exactly the M8 "oracle with a WHY" value. Displayed, never edited.
- **`user_expression`** ⇒ read-only when populated (§10).

No comparator column (§9). No tolerance column unless §7 is approved.

---

## 7. Tolerance review — **APPROVE, but I must correct my Stage 5.2 cost estimate**

> In Stage 5.2 I described tolerance as "a small additive `TestCase` change of the same shape as the M5
> rich-stub fields." **Having now read the model, that was wrong**, and the correction matters enough to lead
> with.

**The real finding is larger than tolerance.** `OracleSpec.expected_return` and
`ExecutionRecord.actual_return` are both `long long` (M-2). **The model cannot represent a floating-point
expected value or a floating-point actual result at all.** Tolerance is the visible symptom of a missing
float path, not a standalone feature.

| Dimension | Assessment |
|---|---|
| **Benefit** | High, and higher than I stated. Float-returning CUTs are common in control code (PID, filters, scaling). Today they cannot be asserted *at all*, not merely "not asserted approximately". |
| **Model impact** | `OracleSpec`: typed expected value (add `expected_return_double` + a value-kind discriminator, or a small tagged union), plus `tolerance` and `tolerance_kind {Absolute, Relative}`. `ExecutionRecord`: the same treatment for `actual_return`. |
| **Renderer impact** | The comparison changes from `==` to a near-equality check; the harness runtime must capture a float actual. **This touches the generated-code path** — the most byte-identity-sensitive area in the engine. |
| **Serialization impact** | Additive; emit only when non-default; no schema bump, following the M5/M6 precedent. v1/v2 documents load unchanged. |
| **UI impact** | Small — one `± tolerance` cell on the Return row, shown only for float-typed returns. |
| **Extensibility** | Relative tolerance and ULP comparison become presentation choices over the same stored fields. **Range comparison comes essentially free**: `expected ± tol` *is* a range, needing only a second presentation of existing data. |

**Recommendation: APPROVE — as its own scoped milestone, not folded into UI work.** It is a vertical slice
through TestModel, the renderer and the harness runtime, and it should carry the same byte-identity gates M5
and M6 did. The editor is designed so the tolerance cell is an additive slot: if this is deferred, the cell
simply does not render and nothing else moves.

---

## 8. Tags review — **APPROVE, as a generalisation of `category`, with one condition**

`TestCase.category` (single string, e.g. `"boundary"`) **already exists** (M-5). Adding a parallel `tags`
vector would create two classification systems that nobody could keep straight.

| Dimension | Assessment |
|---|---|
| **Benefit** | Real: CBT selection, Explorer/Results filtering, search, and later AI grouping all want multi-valued classification. Test generation already *produces* categories, so data exists on day one. |
| **Model impact** | Widen `category` → `std::vector<std::string> categories` (or add `tags` and migrate `category` into it at load). Serialization additive; migration is a one-line v2 read. |
| **UI impact** | Small: a chip row in the editor header, a filter in Explorer/Results, read-only mirror in Properties. |
| **Cost** | Low. |
| **Extensibility** | Strong — the natural selection axis for everything downstream. |

**Condition:** a stored tag with no consumer is dead weight. **Approve the field only together with a
selection predicate** that can filter a run by tag (a `Cbt`/`BuildApi` change). Otherwise this ships storage
that nothing reads, and the UI would be offering a filter that cannot drive a run.

**Recommendation: APPROVE**, implemented as a widening of `category`, paired with the tag-selection predicate.

---

## 9. Comparator review — **REJECT for V1**

| Proposed | Assessment |
|---|---|
| `>`, `>=`, `<`, `<=` | Genuine but uncommon for unit assertions on deterministic C functions; each multiplies the oracle rendering surface and the assertion vocabulary. |
| Range | **Comes free from tolerance** (§7) — `expected ± tol` is a range with a different presentation. No separate mechanism needed. |
| Regex | Requires string expectations, which the model does not have (`expected_return` is `long long`). Would be a much larger change than tolerance. |
| Custom functions | **Reject outright.** This is scripting through the back door and contradicts the founding premise that the Test Editor edits engineering data, not code. |

**An escape hatch already exists:** `OracleSpec.user_expression` holds a user-authored C assertion. It is
populated by M11 for `UserRequired` oracles. Its existence means "no comparators" does not mean "no way to
express an unusual assertion" — it means the UI does not *invite* that path.

**Recommendation: REJECT.** Tolerance plus implicit `==` covers the dominant real cases; range arrives free;
custom functions are explicitly out of scope. Revisit only against measured demand from real projects.

---

## 10. Validation strategy

Continuous, three-tier: **inline field → section banner → Problems panel**, all navigable, all carrying a
code.

| Code | Condition | Severity | Quick fix |
|---|---|---|---|
| `CDI-TEST-001` | Input has no value | Error | — |
| `CDI-TEST-002` | Value not valid for the C type | Error | — |
| `CDI-TEST-017` | No expected value defined | Warning | Add expected return |
| `CDI-TEST-018` | Duplicate expectation for the same target | Error | Remove duplicate |
| `CDI-STUB-009` | Stub configured in this test has no behaviour | Info | Set return value |
| `CDI-STUB-010` | `min_calls > max_calls` | Error | Swap |
| `CDI-STUB-011` | Argument rule on a non-integer parameter (M-3) | Error | Remove rule |
| `CDI-STUB-012` | Duplicate argument rule (same parameter, same value) | Error | Remove duplicate |
| `CDI-STUB-013` | Sequence shorter than `min_calls` — will exhaust | Warning | Extend sequence |
| `CDI-STUB-014` | Call order names a stub not configured in this test | Error | Remove / configure |
| `CDI-ORACLE-002` | Oracle is `UserRequired` and unsatisfied | Warning | — |

**Rules:** validation is never modal; a collapsed section still shows its worst severity glyph; every
Problems entry navigates to the exact field; quick fixes appear only where the remedy is unambiguous.
`user_expression`, when populated, renders read-only with an ⓘ explaining it was authored elsewhere.

---

## 11. Source Viewer design

Docked right of the editor, **read-only**, opened automatically to the CUT.

Syntax highlighting; search (`Ctrl+F`); go-to-line; bookmarks; the CUT's body subtly delimited so it is
distinguishable from surrounding functions. A gutter is reserved — unused in V1, and it is where coverage
will attach (§15) with no layout change.

**Not** an editor: no caret, no edit affordances. Source editing belongs in the user's IDE.

---

## 12. Generated Code Viewer design

Per Stage 5.1 §8 and Stage 5.2 §2.7 — three independent read-only signals:

1. `surface.readonly` tinted background
2. Persistent banner: 🔒 *"Generated from the test model — read-only. Edit the test, not this file."* +
   **[Open owning test]**
3. Cog tab glyph, no caret

Correct naming, per unit not per test: **`Harness (torque.c)`**, **`Stubs (torque.c)`**.

Generated code is an artefact, never the source of truth. The link back to the owning test is the affordance
that enforces this.

---

## 13. Accessibility review

| Concern | Design response |
|---|---|
| Keyboard navigation | Complete: `Tab`/`Shift+Tab` through cells; `Enter` edits; `Esc` cancels; `Space` expands/collapses; `Alt+↑/↓` reorders call order; `Ctrl+N`/`Ctrl+D` new/duplicate test |
| Tab order | Matches visual order exactly; expanding a row inserts its fields into the sequence in place |
| Screen reader | Collapsed summary rows expose their **full** configuration as the accessible name — a screen reader user gets the same information the summary gives a sighted user, not just the function name |
| Colour independence | Every status is glyph + colour (Stage 5.1 §13). Validation severity uses ✗/⚠/ⓘ, never colour alone. **Explicitly fixes the Stage 5.2 §7 defect** — no `●` dots anywhere |
| Focus | 2px `focus.ring`, always drawn, never suppressed for density |
| Validation visibility | Never colour-only; always glyph + text; collapsed sections still show worst severity |
| Greyscale | Editor must pass the mandated per-milestone greyscale screenshot |

---

## 14. Information density review

| Measure | Value |
|---|---|
| Stub row (collapsed) | 22px — a 12-stub unit fits without scrolling |
| Input row | 22px; nested struct/array members indent 12px |
| Section header | 24px, collapsible, state persisted |
| Typical test, all sections expanded | ~28 rows ≈ 620px — fits a 1080p editor pane |
| Array runs | Identical consecutive values collapse to one range row (`[1..3]`), converting O(n) rows to O(distinct) |

**Balance:** density comes from *summarising*, not from shrinking. Nothing is below 11px, no row is under
22px, and no information is hidden to save space — the collapsed summary carries it (§3.1).

---

## 15. Future extensibility review

| Capability | Attaches as | Redesign needed? |
|---|---|---|
| Coverage | Reserved gutter in the Source Viewer + a section + Explorer badge | No |
| Requirements traceability | The Requirements section already exists (`requirement_ids`) | No |
| **Force Real** | **A fourth radio option in the existing stub return group** — already drawn, marked unavailable | No |
| Mutation testing | Results-side; a per-test mutation score column | No |
| AI assistance | A section-level assist affordance (suggest inputs, explain a failure) | No |
| Float expectations (§7) | An additive cell on the Return row | No |
| Tags (§8) | A chip row in the header | No |
| **Non-integer stub returns (M-3)** | Would extend the existing mode group | No — but it is a **real recorded product gap** |

Force Real fitting the existing radio group is a good sign the stub model is factored correctly: the modes
are "where does this stub's return come from?", and "the real function" is simply one more answer.

---

## 16. Wireframe — full editor

```
┌ T_max ──────────────────────────────────────────── ✗ Failed 1.23s ── [▶ Run Test] ┐
│ ⚠ CDI-STUB-009 — 'ext_init' is configured but has no behaviour.          [Fix]   │
├──────────────────────────────────────────────┬────────────────────────────────────┤
│ ▾ INPUTS                    Params 3 · Globals 1 │  Source (torque.c)   [read-only]│
│   rpm        int            4500                 │  118  int CalculateTorque(      │
│   tps        int            80                   │  119        int rpm, int tps) { │
│   mode       enum DriveMode ECO ▾                │  120      int base =            │
│  ⊕ g_state   int (global)   1                    │  121        MapTorque(rpm,tps); │
│   [+ Add input]                                  │  122      int t = ReadSensor(); │
│                                                  │  123      if (t > TEMP_LIMIT)   │
│ ▾ STUB BEHAVIOUR                                 │  124        base =              │
│   ReadSensor()   returns 25                  ⌄   │  125          ApplyDerate(base);│
│ ▾ GetFuelTrim()              int (int rpm)       │  126      return base           │
│     Returns  ( ) Value   (•) Sequence            │  127        + GetFuelTrim();    │
│              25 → 30 → 35                  [+]   │  128  }                         │
│              ( ) By argument                     │                                 │
│              ( ) Call real function  ⓘ V1        │                                 │
│     Calls    ( ) any ( ) exactly (•) between 1–3 │                                 │
│   ext_init()     not configured           ⚠  ⌄   │                                 │
│                                                  │                                 │
│ ▾ CALL ORDER                    ☑ Enforce order  │                                 │
│     1. ext_init      2. ReadSensor   ↑↓          │                                 │
│                                                  │                                 │
│ ▾ EXPECTED                                       │                                 │
│   Return      int           120                  │                                 │
│  ⊕ g_torque   int (global)  250                  │                                 │
│   Oracle  Automatic — derived from stub returns ⓘ│                                 │
│                                                  │                                 │
│ ▸ REQUIREMENTS (2)     ▸ RATIONALE               │                                 │
└──────────────────────────────────────────────────┴─────────────────────────────────┘
```

---

## 17. Final recommendation

### ✅ **Test Editor Approved for WPF Implementation**

The design exposes **every shipped backend capability** — including three that were previously unexposed
(`expected_globals`, global *inputs*, and `OracleSpec.reason`) — invents nothing, keeps the common case to a
single line, and represents engineering data rather than code throughout.

Implementation may begin on: editor shell and section framework, Inputs (all types), Stub Behaviour
(all six capabilities, §3), Call Order, Expected (return + globals), Requirements, Rationale, validation
(§10), Source Viewer, Generated Code Viewer.

### Three model decisions, carried separately

None blocks the editor — each is an additive slot that simply does not render if rejected:

| # | Decision | My recommendation |
|---|---|---|
| 1 | **Float expectations + tolerance** | **Approve as its own milestone.** Correcting Stage 5.2: this is *not* small. The model cannot express a float expected value at all, so this is a vertical slice through TestModel, renderer and harness runtime, and needs the same byte-identity gates as M5/M6. The benefit is correspondingly larger than I claimed — it is a missing capability, not a convenience. |
| 2 | **Tags** | **Approve as a widening of the existing `category`**, not a new parallel field — and only together with a tag-selection predicate, or it is storage nothing reads. |
| 3 | **Comparators** | **Reject.** Range arrives free with tolerance; `user_expression` already exists as the escape hatch; custom functions are scripting by another name. |

### One recorded product gap

**Non-integer stub returns (M-3).** Every rich-stub value in the model is `long long`, so a stub returning a
float, a struct or a typed pointer cannot use sequences or argument rules. The editor handles this honestly
by not offering modes it cannot honour and saying why — but it is a real limitation of the engine, not of
the UI, and it should be on the backlog alongside decision 1, which it closely resembles.
