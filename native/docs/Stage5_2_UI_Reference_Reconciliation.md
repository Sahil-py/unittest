# Stage 5.2 — UI Reference Reconciliation

Reconciles the supplied visual reference (mockup + UI Reference spec) against the frozen **Stage 5**
product architecture and the **Stage 5.1** design system.

**Standing rule confirmed:** the images communicate *what the user should experience*; Stage 5.1 remains the
source of truth for colour, type, spacing, sizing and component styling. Where the reference suggests a
better arrangement that respects both, the reference wins. Where it contradicts the frozen model or exceeds
backend capability, it is resolved below.

**Design only. No implementation.**

---

## A. Adopted from the reference (improves on Stage 5)

| # | Item | Disposition |
|---|---|---|
| A1 | **Four workspace modes** — Editor Focus (`Ctrl+1`), Viewer Focus (`Ctrl+2`), Results Focus (`Ctrl+3`), Full Workspace (`Ctrl+4`) | **Adopted, replacing** the two presets (Authoring/Diagnosing) in Stage 5 §4. Four named, shortcut-bound modes are better: they match the actual phases of the fix loop, and binding them to `Ctrl+1..4` makes layout a keyboard action rather than a mouse chore. Modes only show/hide panels — no functional change. |
| A2 | **Right-edge panel bar** (vertical icon strip) | **Adopted.** A persistent affordance for show/hide/pin per tool window. Solves the discoverability problem of auto-hidden panels without a View menu round-trip. Styled as 16px icon buttons on `surface.chrome`, 24px strip width. |
| A3 | **Per-panel controls** — pin/unpin, auto-hide, float, close | **Adopted.** Extends Stage 5.1 §9; these appear on hover/focus in the panel header as specified there, plus permanently in the panel bar. |
| A4 | **Explicit layout persistence + Reset Layout** | **Adopted.** Layout saves per project and restores on open; `Reset Layout` returns to Full Workspace. |
| A5 | **Filter box in Results** with pass/fail/skip count chips | **Adopted.** Matches Stage 5.1 §9 count badges; reinforces failures-first. |
| A6 | **Menu set** File / Edit / View / Project / Test / Run / Tools / Window / Help | **Adopted**, with the Stage 5 constraint retained: two levels deep maximum; the Command Palette carries discovery. |

---

## B. Conflicts resolved

### B1 — "Solution" is not a concept in this product  *(terminology)*
The status bar shows `Solution: EngineControl │ Environment: EngineControl`. The frozen domain model is
**Project → Environment → Unit → Function → Test Case**; there is no Solution, and here it duplicates the
Environment name.

**Resolution:** the segment reads **`Project:`**. Status bar is `Project │ Environment │ Toolchain │ counts`.
Borrowed IDE vocabulary that doesn't map to our model creates a phantom object users will ask about.

### B2 — Test Results appears twice  *(one home per fact)*
The mockup shows **Test Results** both as a tab in the bottom tab group *and* as a separate docked panel
beside it. Stage 5 §1 requires exactly one home per fact, and the reference's own spec says "only one tab is
active at a time".

**Resolution:** Results is **one** tool window. In Full Workspace the bottom region is split into
`[Problems │ Output │ Run Progress]` + `[Results]` + `[History]` + `[Diff]` as **four sibling docks** — which
is what the mockup actually renders — but Results is never simultaneously a tab *and* a panel. The tab group
holds diagnostics; Results/History/Diff are their own docks.

### B3 — Toggle switch in Properties  *(design system)*
The `Enabled` row uses a pill toggle. Stage 5.1 §1 explicitly rejects rounded mobile-style controls.

**Resolution:** a **14px checkbox** per Stage 5.1 §6. Same meaning, consistent with every other boolean in
the application.

### B4 — Coverage in the run toolbar  *(scope)*
Stage 5 §12 lists coverage visualisation as *future*, and Stage 5.1 marks coverage hidden in V1.

**Resolution:** the Coverage control is **designed but not shipped in V1**. It occupies a reserved slot in
the run toolbar so the layout doesn't shift when it lands. Until then it is absent — not present-and-disabled,
which is worse (see B5's reasoning inverted: a control that never works is noise, whereas a control that
works once the ABI lands is honest).

### B5 — Light theme shown; dark is default
The mockup is light. This is not a conflict — Stage 5.1 specifies both — but confirms the light theme is a
first-class deliverable, not an afterthought.

**Resolution:** unchanged. **Dark remains the default**; light ships at parity. The mockup is a useful light-
theme validation and reinforces the note in Stage 5.1 §18 that light needs a contrast pass on hardware.

### B6 — Run is blue in the reference
The mockup renders Run in blue, not green.

**Resolution:** this **confirms Stage 5.1 §18 decision 1**. Treating it as settled: `brand.primary` for Run,
green reserved for *passed*.

---

## C. Capability gaps — reference exceeds the frozen backend

These are the items that matter most, because designing them in implies backend work that does not exist.

### C1 — "Test Behaviour / Script" editor  *(significant)*
The mockup's right-hand pane is a **code editor** with a `View: Test Script` selector, implying test
behaviour can be authored as script.

The frozen `TestCase` model carries **inputs, expected values and stub configuration** — structured data,
not script. Stage 5 §6 states the Test Editor should "feel like editing structured engineering data rather
than writing code", and the reference's own Test Editor section repeats this.

**Assessment:** as drawn, that pane is **read-only source of the function under test** (it shows
`CalculateTorque`'s body) — which is exactly the Source Viewer and is legitimate and useful: seeing the CUT
beside its inputs is a genuine productivity win.

**Resolution:** adopt the **side-by-side layout** (structured test data left, source right) and drop the
`Test Script` selector. The pane is the **Source Viewer**, read-only, syntax-highlighted, scrolled to the
function. Scripted test behaviour is a **future capability** requiring a model change and is out of scope —
recorded in Stage 5 §12, not designed now.

### C2 — Comparator and Tolerance columns
Expected Output shows `Comparator` (`==`) and `Tolerance` columns. The frozen model stores expected values;
comparator and tolerance are **not** in it.

**Resolution:** **design the columns, ship only what the model supports.** V1 renders the expected value with
an implicit `==`. Comparator/tolerance require an additive `TestCase` change (analogous to the M5 rich-stub
additions) and are deferred. Tolerance is genuinely valuable for floating-point CUTs and is a strong
candidate for the next model increment — but it is a backend change, not a UI one.

### C3 — Debug button
The run toolbar shows **Debug**. There is **no debug capability anywhere in the backend** — no debugger
attach, no breakpoint model, no stepping. The execution seam runs a compiled harness to completion.

**Resolution:** **omitted from V1.** Shipping a Debug button that cannot debug is exactly the dishonesty the
legacy UI's `NotYet()` was written to avoid. Debugger integration is a substantial, separate capability.

### C4 — Tags
Properties shows `Tags: boundary, max`. Not in the frozen model.

**Resolution:** deferred with C2 as an additive model field. Tags are cheap to add and genuinely useful for
selection ("run all boundary tests"), so they pair naturally with the same increment.

### C5 — Requirements
Listed in the Test Editor. This one **is** supported — the M16 schema v2 requirements registry and
`requirement_ids` exist.

**Resolution:** **in scope**, subject to C6.

### C6 — The ABI gap still governs everything
Restating, because the mockup shows a fully populated workspace: **Run, Test Results, Run Progress, History,
Diff-of-runs, statistics and impacted-test selection are all unreachable** until the ABI exports BuildApi,
History, CBT and Coordinator. The mockup depicts the *post-ABI* application.

**Resolution:** unchanged from Stage 5 §9 — the additive ABI extension is the critical path and starts first.
Pre-ABI, those panels exist and render their **empty states** (Stage 5.1 §12), including the "unsupported
feature" state that says *why*.

---

## D. Net V1 scope after reconciliation

**Ships in V1 (pre-ABI):** shell, docking, four workspace modes, panel bar, layout persistence, Project
Explorer, Quick Open, Command Palette, Test Editor (inputs/expected/stubs/requirements/documentation/
validation), Environment Editor, Source Viewer, Generated Code Viewer, Problems, Output, Properties, status
bar, both themes.

**Ships in V1 (post-ABI):** Run toolbar (Run / Run Selected / Run Failed / Run Impacted / Stop), Results,
Run Progress, History, Diff (expected vs actual, run vs run).

**Designed, deferred:** Coverage (reserved toolbar slot), comparator/tolerance, tags, run-vs-run trend charts.

**Out of scope:** Debug, scripted test behaviour.

---

## E. Recommendation

Adopt the reference as the layout and interaction target, with items **B1–B4** corrected and **C1–C4**
resolved as above. Two of these are worth your explicit confirmation, since both remove something visible in
the mockup:

1. **The right-hand pane is the Source Viewer, not a script editor.** This keeps the Test Editor as
   structured data — which both Stage 5 and your own UI Reference call for — while preserving the layout's
   real benefit: the function under test visible beside its test data. If you *do* want scripted test
   behaviour, that is a `TestCase` model change and should be scoped as its own milestone rather than
   absorbed into UI work.
2. **No Debug button in V1.** Nothing in the backend can service it. I'd rather it be absent than present and
   inert.

**Tolerance (C2) is the one deferred item I'd argue for promoting.** Embedded CUTs returning floats are
common, and exact-equality assertions on them are a known source of false failures. It is a small additive
model change of the same shape as the M5 rich-stub fields — worth considering alongside the ABI work rather
than after it.

Everything else in the reference is adopted as drawn.
