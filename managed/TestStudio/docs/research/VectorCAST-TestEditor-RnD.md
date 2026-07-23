# R&D — The Test Case Editor, benchmarked against VectorCAST 2023

**Purpose.** Define the ideal Test Case Editor for CanDoIt, derived from direct observation of
VectorCAST 2023 rather than from memory, and map each element onto what our engine can already
supply.

**Sources and confidence.**

| Source | Confidence | What it establishes |
|---|---|---|
| Two annotated VectorCAST 2023 screenshots (DOOR_LOCK / `CarData`) | **HIGH — observed** | Layout, columns, tree shape, enum dropdown, tab structure, requirement review states |
| Vector webinar transcript, *Unit Testing Done Right* | **HIGH — stated by the vendor** | Intent behind the features: isolation, one-thing-per-test, requirement traceability, control flow |
| Everything else | **INFERRED — marked inline** | Never presented as fact |

**Standing constraint (unchanged):** VectorCAST is an *informative reference*, not our
specification. We do not copy implementation. Where our engine is stronger, we do not regress to
match. Where the observed design is better than ours, we say so plainly — this document contains
one such case where our current build is wrong.

---

## 1. What was actually observed

### 1.1 The test tree — four levels, not three

```
DOOR_LOCK                                   ← environment          ✓  ▓▓▓
├── Compound Tests                          ← ordered sequences of test cases
├── Initialization Tests                    ← runs before everything
└── CarData                                 ← UNIT (translation unit)
    ├── CarData::CarData(int,EngineRunning_t,CrashDetected_t…)   ← SUBPROGRAM  ✓ ✓ ▓▓▓
    │   ├── ☐ CrashDetected_CRASH           ← TEST CASE            ✓
    │   ├── ☐ Default
    │   ├── ☐ EngineRunning_ON
    │   ├── ■ LockMode_MANUAL_LOCK          ← selected
    │   ├── ☐ LockState_LOCKED
    │   ├── ☐ VIN_0
    │   └── ☑ Velocity_0
    ├── CarData::checkAutoLock                                     ✓ ✓
    │   ├── ☐ checkAutoLock.LOCKED
    │   └── ☐ checkAutoLock.UNLOCKED
    ├── CarData::get_LockMode                ← no children: no tests yet
    └── …
```

Five observations that matter:

1. **Every subprogram is listed, tested or not.** `CarData::get_LockMode` appears with no children.
   The tree is the *unit's surface*, not a list of what happens to have tests. An untested function
   is visible as untested — you cannot overlook what you can see.
2. **Test cases carry checkboxes** — batch selection for execution. Independent of tree selection.
3. **Two tick columns plus a coverage bar** per row (see §1.2).
4. **Test names encode intent**: `LockMode_MANUAL_LOCK`, `checkAutoLock.LOCKED`. The `.` form
   appears on non-constructor subprograms — *inferred*: `<subprogram>.<case>` disambiguates cases
   sharing a name across subprograms.
5. **Compound and Initialization tests are first-class siblings of the unit**, not buried in a menu.

### 1.2 Status columns and the hover aggregate

Hovering a subprogram shows:

```
Testcases Passed   13/13   100%
Statement Status    7/9     77%
```

Two independent axes, never conflated:

- **Did the tests pass** — 13/13.
- **How much of the code did they touch** — 7/9 statements.

100% passing at 77% coverage is exactly the situation a certification reviewer must see. A single
green tick would hide it. *Inferred*: the two tick columns correspond to these two axes, and the
green bar is the coverage percentage.

### 1.3 The Parameter Tree — the central finding

| Parameter | Type | Input Values | Expected Values |
|---|---|---|---|
| `USER_GLOBALS_VCAST` | | | |
| `CarData` | | | |
| ⊞ `<<SBF>>` | | | |
| ⊞ `<<GLOBAL>>` | | | |
| ⊟ `CarData::CarData(int,Engine…` *(highlighted)* | | | |
| &nbsp;&nbsp;`VIN` | `int` | | |
| &nbsp;&nbsp;`EngineRunning` | `enum` | | |
| &nbsp;&nbsp;`CrashDetected` | `enum` | | |
| &nbsp;&nbsp;`LockState` | `enum` | | |
| &nbsp;&nbsp;`LockMode` | `enum` | **MANUAL_LOCK** *(green)* | **MANUAL_LOCK** *(green)* |
| &nbsp;&nbsp;`Velocity` | `short` | | |

**One tree. Input and Expected are COLUMNS on the same row.**

This is the single most important thing in the screenshots, and **our current build gets it wrong.**
WI-07 as I shipped it renders three separate lists — Input values, Expected values, Stub behaviour.
That forces the reader to hold `LockMode` in their head and find it again in a second list. In the
observed design, a parameter and its expectation are one line, and the eye travels sideways.

The correction is recorded as a defect in §4, not deferred as a preference.

Also observed:

- **Green cell fill marks values that are set.** Empty cells are visibly empty. At a glance you can
  see this test drives one parameter and checks one parameter — the transcript's
  "each test tests only one thing," made visual.
- **Special roots** — `USER_GLOBALS_VCAST` (user-declared globals), `<<GLOBAL>>` (the unit's
  globals), `<<SBF>>` (*inferred*: **S**tubbed **B**y **F**unction — the stubs for this test).
- **The subprogram under test is highlighted** in the tree, distinguishing it from context.
- **A `Type` column carries the C type verbatim** — `int`, `enum`, `short`.
- **Header has a filter icon**; the status bar has **"Display Referenced Items Only."** Essential:
  a unit with 200 globals is unusable without it.

### 1.4 The enum dropdown — and why enum is the easy case

Clicking the `LockMode` input cell turns it into a combo box listing exactly `AUTO_LOCK` and
`MANUAL_LOCK`, parsed from the source. The transcript is explicit that this comes from parsing the
enumeration.

**Enum is the simplest instance of a general rule: the editor's value control is chosen by the
resolved C type.** The hard cases are the aggregates, and they are what §3 designs for:

| C construct | What the editor must offer |
|---|---|
| `enum` | dropdown of enumerators |
| `_Bool` | dropdown, or a checkbox |
| integer / float | free entry, ideally with the plan's boundary values offered |
| `char*` / string | free entry with quoting rules |
| **`struct`** | **expandable node; one child row per field, recursively** |
| **`union`** | **expandable node plus a discriminator: which member is active** |
| **array** | **expandable node; one row per element, plus a length** |
| **pointer** | **null / points-to-a-value / points-to-an-array — and the target is itself a subtree** |
| **bitfield** | **numeric entry constrained to the declared width** |
| function pointer | null / stub callback |
| recursive type (`struct node { struct node* next; }`) | expand on demand, never eagerly |

### 1.5 The three view tabs

`Parameter Tree` · `Control Flow` · `Execution Report` — each with its own ✓.

**Control Flow deserves attention.** Per the transcript, it records which other units the unit under
test called, so that isolation itself is *asserted*: this unit "shouldn't be calling any other units
outside of it," and the tab confirms "the control flows matched."

That is a **behavioural oracle over the call sequence**, distinct from a value oracle. It catches a
class of defect values cannot: a function that returns the right answer while calling the wrong
collaborator.

**We already have the data.** `TestCase::expected_call_order` (M5 Rich SmartStubs) exists and is
persisted. It is not surfaced anywhere.

### 1.6 The lower panel

`Notes` · `Testcase User Code` · `Options` · `Requirements` · `Import Log`

**Testcase User Code** — Input and Expected each with `Enable`, `Test Compile`, `Clear` and a code
box, for logic not attached to any single parameter. `Test Compile` is the notable part: user code
is compile-checked *in place*, before a run.

**Requirements** — two panels:

- *Project Requirements*: the imported set (`[CSV] D:\1-work\demos\…`), ids like
  `ACT_COMM-DOOR_LOCK_LL_REQ-1`.
- *Test Case Requirements*: `ID | Title | Status`, a filter row, a **Mark All As Reviewed** button,
  and a **Done** badge.

The transcript describes the workflow this serves: when a requirement changes, its linked test cases
are **flagged red — "Needs review."** The engineer inspects the test, confirms it still satisfies the
new wording, and marks it reviewed, turning it green.

**This is the deepest idea in the product.** A requirement edit does not silently invalidate the
evidence; it *visibly* invalidates it until a human re-attests. It is the same principle this
project already applies elsewhere: never let something become quietly untrue.

---

## 2. Gap analysis against CanDoIt

Grounded — every "we have" below was verified in the source while writing this.

| # | Capability | CanDoIt today | Gap |
|---|---|---|---|
| 1 | Unit → subprogram → case tree | Function → case (Test Explorer) | No unit level; **untested functions absent from the test tree** |
| 2 | Untested subprograms visible | Functions pane lists them separately | Two places to look instead of one |
| 3 | Pass **and** coverage per node | Both measured (M13); neither on the tree | Surfacing only |
| 4 | Hover aggregate | — | Trivial once (3) lands |
| 5 | Case checkboxes for batch run | — | Needs a selection model |
| 6 | **Unified parameter tree** | **Three separate flat lists** | **Wrong shape — see §4** |
| 7 | `Type` column | `TypeText` carried in `TestInputRef` | Surfacing only |
| 8 | Enum dropdown | `interesting_values` holds enumerators (`strategy_engine.cpp:382`) | Not on the ABI; not bound |
| 9 | **Struct / array / union / pointer editing** | **`InputValue.value` is a scalar string** | **WI-08 — genuine redesign** |
| 10 | `<<GLOBAL>>` / `<<SBF>>` grouping | Globals and stubs modelled, ungrouped | Presentation |
| 11 | "Display Referenced Items Only" | — | Presentation; needed before big units are usable |
| 12 | Green "value is set" affordance | — | Presentation |
| 13 | Control Flow tab | `expected_call_order` persisted, **never shown** | Surfacing + verification |
| 14 | Execution Report tab | `ExecutionRecord` + `detail` persisted | Surfacing (WI-21) |
| 15 | Notes | — | Additive field |
| 16 | Testcase User Code + **Test Compile** | `user_expression` renders (WI-03) | No UI, no compile check |
| 17 | Requirements panel | `RequirementSpec` registry with `id/text/source/asil/status` (M16) | Not shown in the editor |
| 18 | **Requirement-change → Needs review** | `RequirementSpec.status` exists; **no change detection, no review state** | **Highest-value missing behaviour** |
| 19 | Compound tests | — | New concept |
| 20 | Initialization tests | — | New concept |

**Where we are already ahead** — do not regress these to imitate the screenshots:

- `justification` — *why this test exists*, generated per case.
- `oracle_reason` — *why the oracle was classified as it was*, including carried-state analysis.
- `Origin` / preservation — an explicit, field-level answer to "what will regeneration do to my
  edits" (WI-01…05). The screenshots show no equivalent.
- `enabled` with a **counted, reported skip** — a disabled test cannot silently shrink the total.

---

## 3. The ideal setup

### 3.1 Layout

```
┌────────────────────────────────────────────────────────────────────────────┐
│ ◤ classify   ◢                                              [Passed]       │
├──────────────┬─────────────────────────────────────────────────────────────┤
│ TEST CASES   │  Parameter          Type      Input Values   Expected Values │
│              │  ─────────────────────────────────────────────────────────── │
│ ☐ boundary_1 │  ⊞ <<GLOBAL>>                                                │
│ ■ boundary_2 │  ⊞ <<STUBS>>                                                 │
│ ☐ null_ptr   │  ⊟ classify(int, Config*)          ← highlighted             │
│ ☑ enum_all   │      speed          int        101            —              │
│              │    ⊟ cfg            Config*     → value                      │
│ [Generated]  │      ⊟ (*cfg)       Config                                   │
│ [Edited]     │          mode       enum       ▾ AUTO        AUTO            │
│ [Manual]     │        ⊟ limits     Limit[4]   4 elements                    │
│              │            [0]      Limit                                    │
│              │              lo     short      0                             │
│              │              hi     short      100                           │
│              │            [1] …                                             │
│              │      return         int        —              1              │
├──────────────┴─────────────────────────────────────────────────────────────┤
│  Parameter Tree │ Control Flow │ Coverage │ Execution Report                │
├────────────────────────────────────────────────────────────────────────────┤
│  Notes │ User Code │ Requirements │ Why this test exists │ Options          │
└────────────────────────────────────────────────────────────────────────────┘
```

Deviations from the observed design, each deliberate:

- **"Why this test exists"** is a tab of its own. `justification` and `oracle_reason` are generated
  for every case and are the strongest thing we have that VectorCAST does not.
- **Coverage** is a view tab. We measure per-test coverage (M13); the screenshots show coverage only
  in the tree.
- **Ownership badges** (Generated / Edited / Manual) sit under the case list, because what
  regeneration will do to a test is the thing an engineer most needs before touching it.

### 3.2 The value model — `ValueNode`

The redesign WI-08 already anticipates. `InputValue.value` is a scalar string; **no additive field
on a flat record can express a tree.** This is the one place extension is genuinely insufficient.

```cpp
enum class ValueKind : std::uint8_t {
    Scalar, Enum, Bool, Pointer, Struct, Union, Array, Bitfield, FunctionPtr, Opaque
};

struct ValueNode {
    std::string name;        // "speed", "cfg", "mode", "[0]", "(*cfg)"
    std::string type_text;   // as written: "int", "Config*", "Limit[4]"
    ValueKind   kind = ValueKind::Scalar;

    std::string value;       // Scalar/Enum/Bool/Bitfield; empty = not set (NOT "zero")
    std::vector<ValueNode> children;   // Struct fields / Array elements / Pointer target

    std::string discriminator;         // Union: which member is active
    std::uint32_t bit_width = 0;       // Bitfield
    std::uint32_t extent    = 0;       // Array: declared length (0 = incomplete [])
    bool          is_null   = false;   // Pointer: null vs points-to-children[0]
    bool          truncated = false;   // expansion stopped (recursion/depth) - see below
};
```

Design rules, each with its reason:

1. **Empty ≠ zero.** A parameter nobody set must be distinguishable from one deliberately set to 0.
   Collapsing them would silently turn "untested" into "tested with 0".
2. **`InputValue` keeps `value` and gains an optional `ValueNode root`.** v2 documents load
   unchanged and the renderer keeps its current path for scalars — the overwhelming majority.
3. **A pointer's target is a child, not a sibling.** `cfg` and `(*cfg)` are different things and
   conflating them makes null-vs-points-to-garbage inexpressible.
4. **Recursion is bounded by expansion, not by the model.** `struct node { struct node* next; }` is
   infinite; the tree expands on demand and sets `truncated` when it stops. **`truncated` must be
   rendered** — an invisible truncation is a silent absence, this project's characteristic defect.
5. **Unions carry a discriminator.** Writing two members of a union is not a test, it is undefined
   behaviour; the editor must force a choice.
6. **`Opaque` is a real answer.** A type we cannot decompose (incomplete, opaque handle) says so
   rather than presenting an empty struct that looks fully specified.

### 3.3 The engine can already supply this

Verified while writing:

| Need | Where it lives |
|---|---|
| Pointer / array / function shape | `frontend::Type{kind, inner, array_size}` — `ast.h:71-90` |
| Struct / union / enum tag | `TypeKind::Tag` + `TagKind` + `tag_def` |
| Fields in declaration order | `semantic::Scope::members_in_order` |
| Enumerators | already harvested — `strategy_engine.cpp:378-383` |
| Bitfield | `Decl::is_bitfield` (`ast.h:161`); width in `Decl::init` |
| Typedef resolution | `Type::resolved` |
| Recommended values per parameter | `TestPlan` `interesting_values`, on the ABI as `cdi_plan_param.value_count` |

**No new analysis is required.** WI-08 is a *modelling and plumbing* problem — carrying a shape the
frontend already understands through `builder → serialization → ABI → UI` — not a compiler problem.
That materially lowers the roadmap's stated risk, though it still touches four proven subsystems.

### 3.4 Requirement review state — the highest-value item

`RequirementSpec` gains:

```cpp
std::string text_hash;      // hash of the requirement text AT LINK TIME
std::string reviewed_by;
std::string reviewed_at;
```

A link is **stale** when the requirement's current text hash differs from the hash recorded when it
was linked. Stale links render red with *Needs review*; the engineer re-attests and it goes green.

Two rules follow directly from principles this project already enforces:

- **Re-attestation is never automatic.** Only a human clears it. Auto-clearing would make the
  evidence a tautology — the same reason a golden baseline detects *change*, not *correctness*.
- **A stale link must not silently pass.** It is not an error either; it is *unverified*, and the
  report must be able to say so.

---

## 4. Defect found by this exercise

> **WI-07-D1 — the Test Case Editor renders three lists where it should render one tree.**
>
> Shipped: separate `Inputs`, `Expected` and `Stubs` collections. Observed design: **one parameter
> tree with Input and Expected as adjacent columns on the same row.**
>
> Why it matters beyond taste: with separate lists the reader must match `LockMode` in list A to
> `LockMode` in list B by name, and a parameter that is driven but *not* checked looks identical to
> one that is checked — the very distinction a reviewer is auditing. The unified row makes
> "driven but unverified" visible as an empty cell.
>
> **Not a WI-08 dependency.** The two-column grid is correct for scalars today; WI-08 adds depth to
> the rows, not the columns. Fix the shape first, then deepen it.

---

## 5. Recommended sequence

| Step | Item | Why here |
|---|---|---|
| 1 | **WI-07-D1** — unify into a two-column parameter grid | Cheap, corrects a shipped mistake, and every later item builds on this shape |
| 2 | Type column · green "is set" fill · `<<GLOBAL>>` / `<<STUBS>>` roots | Presentation over data we already hold |
| 3 | **Enum dropdown** end-to-end | Smallest complete instance of type-driven editing; forces `interesting_values` onto the ABI, which every other type then reuses |
| 4 | **WI-08 spike — ONE struct-typed CUT** | Roadmap's own mitigation. Prove `ValueNode` through builder → serialization → ABI → UI before sizing the milestone |
| 5 | WI-08 proper — struct, array, pointer, union, bitfield | The bulk of the type work |
| 6 | Control Flow tab | `expected_call_order` is persisted and invisible today |
| 7 | Execution Report + baseline comparison (WI-20/21) | Data already stored |
| 8 | Requirement review state | Highest value; independent of the type work, so it can run in parallel |
| 9 | "Display Referenced Items Only" + filter | Becomes necessary once trees are deep |
| 10 | Compound / Initialization tests | New concepts; last |

---

## 6. Open questions

1. **Is `<<SBF>>` "Stubbed By Function"?** *Inferred from context.* Does not block anything — our
   grouping can be named `<<STUBS>>` regardless.
2. **What does the second tick column mean?** *Inferred* to be coverage, from the hover aggregate
   showing two axes. Worth confirming if an evaluation licence appears.
3. **How does VectorCAST render a 4096-element array?** Unobserved. Our answer, chosen
   independently: show the extent, expand on demand, and offer a fill-range rather than 4096 rows.
4. **Does `Test Compile` compile only the snippet, or the whole harness?** Unobserved. Ours should
   compile the real harness — a snippet that compiles alone but not in place would be a false green.
