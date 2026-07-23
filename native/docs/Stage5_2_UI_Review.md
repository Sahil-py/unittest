# Stage 5.2 — UI Review & Refinement

Formal review of the supplied mockups against the frozen **Stage 5** architecture, the frozen **Stage 5.1**
design system, and the frozen backend model. Supersedes the earlier reconciliation note.

**Design review only. No implementation.**

**Verdict: CONDITIONAL GO.** Shell, docking, workspace modes, design-system layer, Explorer and viewers are
**approved for WPF implementation**. The **Test Editor is not approved** until three items are resolved
(§10). Detail below.

---

## 1. UI Review Report

### 1.1 Good design decisions worth keeping

| # | Decision | Why it stays |
|---|---|---|
| G1 | Four workspace modes on `Ctrl+1..4` | Matches the real phases of the fix loop; makes layout a keyboard reflex. **Better than the two presets in Stage 5** — adopted, replacing them. |
| G2 | Right-edge panel bar | Solves discoverability of auto-hidden panels without a View-menu round trip. |
| G3 | Structured test data left, source right | The genuine productivity win of the mockup: the function under test visible beside its inputs. Keep the *layout*; see C1 for the pane's identity. |
| G4 | Inline `+ Add Input` / `+ Add Expected` affordances | Authoring stays in place; no modal, no wizard. |
| G5 | Problems carrying `CDI-CONFIG-003` / `CDI-TEST-017` / `CDI-STUB-009` codes with a Location column | Exactly the diagnostic contract Stage 5.1 §11 specifies. Location is navigable — keep. |
| G6 | Results header count chips (`1 Failed · 3 Passed · 0 Skipped`) with filter | Failures-first, matches Stage 5.1 §9. |
| G7 | Run rendered in `brand.primary` blue | Confirms Stage 5.1 §18 decision 1. Settled. |
| G8 | Breadcrumb + Explorer + Quick Open all present | Three independent navigation paths, per Stage 5 §3. |
| G9 | Diff legend (Added / Removed / Changed) | Explicit, colour-independent. |
| G10 | Density — 22px rows, compact headers, no decorative whitespace | On-system. |

---

## 2. Screen-by-screen corrections

### 2.1 Main Menu — **approved as drawn**
`File Edit View Project Test Run Tools Window Help`. Backend-aligned, two levels deep maximum, Command
Palette carries discovery. No change.

### 2.2 Run Toolbar — **4 corrections**

| Item | Finding | Correction |
|---|---|---|
| **Debug** | No debug capability exists anywhere in the backend — no attach, no breakpoints, no stepping. The execution seam runs a compiled harness to completion. | **Remove.** |
| **Coverage ▾** | Coverage instrumentation exists (M13) but is not exposed through the ABI and is out of V1 scope. | **Remove from V1.** Do not ship disabled. |
| **Refresh** | Ambiguous verb — refreshes what? Re-analysis is a deliberate, slow, cancellable operation in this product. | **Rename `Re-analyze`**, with a progress indicator and cancel. |
| **`+` and `AD` avatar** | Implies a user/account/cloud model. **No such model exists.** | **Remove both.** |

Retained: Run (split), Run Impacted, Stop, Environment, Toolchain, Search, Help, Notifications.
Add per Stage 5: **Run Selected** and **Run Failed** in the Run split menu.

### 2.3 Breadcrumb — **1 correction**
Drawn as `EngineControl › torque.c › CalculateTorque › T_max` — starts at Environment, omitting Project.

**Correction:** render all five segments — `Project › Environment › Unit › Function › Test Case`. Each
segment stays a sibling dropdown.

*Mockup note:* the Project and Environment are both named `EngineControl`, which makes them look like one
object. Use distinct names in all future mockups.

### 2.4 Project Explorer — **1 significant correction**
The tree renders `EngineControl (Project) › Environments › EngineControl › src › torque.c › …` with
additional top-level `drivers` and `tests` folders.

**Finding:** this conflates the **filesystem** with the **domain model**. The frozen model is
`Project → Environment → Unit → Function → Test Case`. There is no folder concept, no `src` node, and — most
importantly — **no `tests` folder**: test cases live under functions, not in a directory. A `tests` node
invites users to look for their tests in the wrong place.

**Correction:** the tree renders the domain model only. Units appear directly under their Environment (they
*are* a flat, role-tagged list in the model). "Group by folder" may exist as a **view toggle** that affects
display only — never as a model node. Remove `src`, `drivers`, `tests` nodes.

Retained: filter box, status glyphs, badges, context menus.

### 2.5 Test Editor — **the most-corrected screen**

| Item | Finding | Correction |
|---|---|---|
| **"Test Behaviour / Script" pane + `View: Test Script`** | Implies test behaviour is authored as script. The frozen `TestCase` model holds structured data only. What is actually *drawn* is `CalculateTorque`'s body — i.e. the source. | **Keep the split layout; retitle the pane `Source (torque.c)` and mark it read-only.** Remove the `View: Test Script` selector. |
| **Stub Behaviour → "Script" column** | Same unsupported capability. | **Remove the column.** |
| **Stub Behaviour → "Dependency" column** | Not backend vocabulary. | **Rename `Stubbed Function`.** |
| **Stub Behaviour — only single return values** | **Missing functionality.** M5 delivered rich stubs the UI does not expose: `return_sequence`, per-argument rules (`arg_rules`), `min_calls`/`max_calls`, and `expected_call_order`. The backend can do more than this screen offers. | **Redesign required** — see §10 B-1. Use the progressive-disclosure pattern already specified in Stage 5 §12. |
| **Expected Output → Comparator / Tolerance** | Neither exists in the frozen model. | **Remove from V1** unless tolerance is explicitly promoted (§9). V1 renders expected values with an implicit `==`. |
| **No Requirements section** | **Missing functionality.** M16 schema v2 provides a requirements registry and `requirement_ids` — supported today, absent from the UI. | **Add a Requirements section.** |
| **No Notes/Documentation field** | Called for by the UI Reference. | **Add**, if the model carries it; otherwise defer with tags. |
| **No inline validation** | Stage 5.1 §11 requires validation banners in the editor. Problems shows `CDI-*` codes but the editor does not. | **Add the inline validation banner** with code + Fix action. |
| **No "Add Test Case" affordance** | Only inputs/expected/dependencies can be added. | **Add**, bound to `Ctrl+N`; duplicate on `Ctrl+D`. |

### 2.6 Source Viewer — **approved with 1 correction**
Read-only, syntax-highlighted, navigable, searchable. **Correction:** drop the `[Read-Only]` text suffix from
the tab — Stage 5.1 §8 already carries read-only via tinted surface, banner and glyph; the suffix is a fourth
redundant signal that eats tab width.

### 2.7 Generated Code Viewer — **2 backend inconsistencies**

| Tab as drawn | Finding | Correction |
|---|---|---|
| `Harness (T_max)` | **Contradicts build-once/run-many.** The harness is built **once per unit** and contains *all* its tests. A per-test harness is not a thing this engine produces. | **`Harness (torque.c)`** |
| `Stub (CalculateTorque)` | `CalculateTorque` is the **CUT**, not a stub. Stubs are generated for a unit's *stubbed* functions. | **`Stubs (torque.c)`** |

Both must show the three read-only signals from Stage 5.1 §8 (tinted surface, lock banner with "edit the
test, not this file", cog tab glyph, no caret).

### 2.8 Properties — **2 corrections**

| Item | Finding | Correction |
|---|---|---|
| **`Status ● Failed`** | **Accessibility violation.** A filled dot is the *same shape* for pass and fail — meaning carried by colour alone, which Stage 5.1 §13 forbids. | **Use `✗` / `✓` glyphs.** |
| **`Tags: boundary, max`** | Not in the frozen model. | **Remove from V1** unless promoted (§9). |
| **`Line 120`** | A test case has no source line; this is presumably the *function's* line. | **Relabel `Function line`** or remove. |

`Statistics (Environment)` is retained as a *summary* — its authoritative home is History, and it must link
there (§4).

### 2.9 Problems — **approved as drawn**
Severity / Code / Description / Location, distinct glyphs per severity, navigable locations. On-system.

### 2.10 Results — **approved as drawn**, subject to the duplication fix in §4.

### 2.11 History — **1 correction**
The `Result` column renders `● Failed` / `● Passed` — **colour-only again**. **Correction: `✗` / `✓`.**

### 2.12 Diff Viewer — **approved as drawn.** Side-by-side, legend present, colour-independent.

### 2.13 Status Bar — **2 corrections**

| Item | Finding | Correction |
|---|---|---|
| `Solution: EngineControl` | **"Solution" does not exist in this product's vocabulary**, and here it duplicates the Environment name. | **`Project:`** |
| Segment set | — | `Project │ Environment │ Toolchain │ counts │ impacted │ last run │ background op`, per Stage 5.1 §10. |

### 2.14 Workspace Modes — **approved.** See §6.

### 2.15 Panel Bar — **approved.** Pin/unpin, auto-hide, float, close. Add **Reset Layout**.

### 2.16 Command Palette / Quick Open — **not depicted**
Specified in Stage 5 §3 and Stage 5.1 §16. **Not blocking** — the specs are sufficient to implement — but
they should be mocked before the shell milestone closes.

---

## 3. Backend alignment report

| UI element | Backend concept | Status |
|---|---|---|
| Project, Environment, Unit, Function, Test Case | Frozen domain model | ✅ |
| Test Inputs | `TestCase` inputs | ✅ |
| Expected Output (value) | `TestCase` expected | ✅ |
| Stub Behaviour (single return) | `StubConfig` | ✅ |
| Stub sequences / arg rules / call bounds / order | M5 rich stubs | ⚠️ **supported but not exposed** |
| Requirements | M16 registry + `requirement_ids` | ⚠️ **supported but not exposed** |
| Source Viewer | source files | ✅ |
| Harness / Stubs viewer | generated artefacts | ✅ *(naming corrected, §2.7)* |
| Environment Settings | Environment model + `CDI-CONFIG` validation | ✅ |
| Problems | validation diagnostics | ✅ |
| Results, Run Progress | BuildApi `SessionReport`, `ProgressEvent` | 🔒 **blocked on ABI** |
| History, Statistics | History `HistoryStore` | 🔒 **blocked on ABI** |
| Run Impacted | Cbt `TestSelection` | 🔒 **blocked on ABI** |
| Diff (run vs run) | History | 🔒 **blocked on ABI** |
| **Debug** | — | ❌ **no backend capability** |
| **Test / stub scripts** | — | ❌ **not in the model** |
| **Comparator, Tolerance** | — | ❌ **not in the model** |
| **Tags** | — | ❌ **not in the model** |
| **Coverage (exposed)** | M13 exists, not exported | ❌ **not reachable** |
| **User account / avatar** | — | ❌ **no such model** |

**Pre-ABI behaviour (restated):** Run, Results, Run Progress, History, Diff and CBT render **empty states
that say why** (Stage 5.1 §12) — not disabled controls, not fake data.

---

## 4. Terminology audit

| Drawn | Correct term | Note |
|---|---|---|
| Solution | **Project** | No Solution concept |
| Dependency *(stub table)* | **Stubbed Function** | |
| `src` / `drivers` / `tests` *(tree nodes)* | *(removed)* | Filesystem, not domain |
| `Harness (T_max)` | **Harness (torque.c)** | Harness is per unit |
| `Stub (CalculateTorque)` | **Stubs (torque.c)** | CUT is not a stub |
| Refresh | **Re-analyze** | Ambiguous verb |
| Test Behaviour / Script | **Source (torque.c)** | |

**Vocabulary is closed.** Permitted nouns: Project, Environment, Unit, Function, Test Case, Stub, Harness,
Requirement, Run, Result, Toolchain. Anything else requires a backend concept first.

### One Home Per Fact

| Fact | Authoritative home | Duplication found | Resolution |
|---|---|---|---|
| Run outcomes | **Results** tool window | Appears as a *bottom tab* **and** a *separate dock* | One tool window. Bottom region = `[Problems │ Output │ Run Progress]` + `[Results]` + `[History]` + `[Diff]` as four sibling docks |
| Run history | **History** tool window | Same duplication; also summarised in Properties | Same fix. Properties keeps a *read-only summary* that navigates to History |
| Diagnostics | **Problems** | none | — |
| Generated code | **Generated Code Viewer** | none | — |
| Selection metadata | **Properties** | none | — |

---

## 5. Workflow validation

| Step | Supported? | Notes |
|---|---|---|
| Open Project | ✅ | Welcome page + MRU |
| Select Environment | ✅ | Explorer, breadcrumb, toolbar, status bar |
| Select Unit | ✅ | after Explorer correction §2.4 |
| Select Function | ✅ | Explorer / Quick Open |
| Edit Test | ⚠️ | blocked on Test Editor corrections §2.5 |
| Run | 🔒 | ABI |
| Review Results | 🔒 | ABI |
| Investigate Failure | 🔒 | Results → `F8` → editor + Diff |
| Repeat | ✅ | build-once/run-many makes re-run the fast path |

**The workflow is correctly expressed by the layout.** No navigational dead ends; every step has a keyboard
path. No wizards anywhere — Environment setup is an editor, as required.

---

## 6. Workspace mode validation

| Mode | Visible | Verdict |
|---|---|---|
| **Editor Focus** `Ctrl+1` | Explorer, Editor, Properties (optional) | ✅ Every panel earns its place; diagnostics correctly hidden during authoring |
| **Viewer Focus** `Ctrl+2` | Explorer, Source/Generated Viewer, Diff | ✅ Properties correctly hidden — irrelevant when reading code |
| **Results Focus** `Ctrl+3` | Results, History, Output, Problems, Diff | ✅ Explorer optional is right; correct for the debug loop |
| **Full Workspace** `Ctrl+4` | All | ✅ Multi-monitor / experienced users |

**No panel is visible merely because there was room.** One requirement added: modes must be **restorable but
not sticky** — a user's manual adjustment within a mode persists per project, and `Reset Layout` returns to
the mode default.

---

## 7. Accessibility review

| Check | Result |
|---|---|
| Icon + colour, never colour alone | ❌ **FAILS in two places** — Properties `● Failed` and History `Result` column use a dot whose shape is identical for pass and fail. **Must become `✓`/`✗`.** Everywhere else (Results, Problems, Explorer) is correct |
| Greyscale readability | ❌ fails for the same two elements; passes elsewhere |
| Keyboard navigation | ✅ every action has a path; `F6` panel cycling, `Ctrl+1..4` layouts, `F8` next failure |
| Focus order | ✅ matches visual order; 2px `focus.ring` per Stage 5.1 §13 |
| Contrast | ⚠️ light theme still needs the hardware pass flagged in Stage 5.1 §18 |
| Spacing / density | ✅ on-grid |
| High DPI | ⚠️ untested — verify at 125/150/200% during the shell milestone |

**The greyscale check must run each milestone.** This exact class of regression is why Stage 5.1 mandated it,
and the very first mockup reproduced it twice — the rule is doing its job.

---

## 8. Information density review

**Overall: good.** 22px rows, compact headers, no decorative whitespace, no oversized icons. The Full
Workspace screenshot carries roughly four times the useful information of the legacy WinForms UI at the same
resolution.

Opportunities to simplify and densify:

| # | Opportunity |
|---|---|
| D1 | Removing Debug, Coverage, `+`, avatar and the `[Read-Only]` tab suffixes reclaims real toolbar and tab-strip width for no functional loss |
| D2 | The Test Inputs `Description` column is the widest column and rarely populated — make it optional (view toggle), default off |
| D3 | Bottom region with four sibling docks is dense but near the practical limit at 1080p — Full Workspace should be documented as **multi-monitor / ≥1440p recommended** |
| D4 | Properties `Statistics` block is 4 rows for 4 numbers — collapse to a single line (`15 runs · 12 ✓ · 3 ✗ · 0 ○`) and reclaim the space |
| D5 | Removing the `src`/`drivers`/`tests` folder nodes removes two levels of indentation from every Explorer row |

---

## 9. Product decisions required from you

Three items are **not** engineering calls — they need your ruling, and two of them gate the Test Editor:

| # | Item | Recommendation |
|---|---|---|
| P1 | **Tolerance** — promote to the model, or drop from the UI? | **Promote.** Embedded CUTs returning floats are common, and exact-equality assertions on them are a known false-failure source. It is a small additive `TestCase` change of the same shape as the M5 rich-stub fields. |
| P2 | **Tags** — promote or drop? | **Promote alongside P1.** Cheap, and enables selection ("run all boundary tests"), which pairs naturally with CBT. |
| P3 | **Custom comparators** — promote or drop? | **Drop.** Substantially more model and rendering surface than tolerance, with much weaker justification. Implicit `==` plus tolerance covers the real cases. |

---

## 10. Blocking issues

| # | Blocker | Owner | Gates |
|---|---|---|---|
| **B-1** | **Rich stub editor is undesigned.** M5 shipped sequences, per-argument rules, call bounds and call order; the mockup exposes only single return values. The UI must not under-expose a delivered capability. | Design | Test Editor |
| **B-2** | **P1/P2 unresolved** (tolerance, tags) — determines whether Expected Output and Properties carry those columns. | You | Test Editor |
| **B-3** | **ABI extension not started.** Run/Results/Progress/History/Diff/CBT are unreachable. | Native | Run experience |

Everything else in this review is a **specified correction**, not an open question — the implementation team
can apply them without further architectural decisions.

---

## 11. Final implementation recommendations & Go / No-Go

### ✅ **Approved for WPF implementation — now**
1. **Design-system layer** — token resource dictionaries (Stage 5.1 §14) and control catalogue (§6). Start here; everything composes from it.
2. **Shell** — window, docking, panel bar, four workspace modes, layout persistence, Reset Layout.
3. **Navigation** — Project Explorer (domain-model tree per §2.4), breadcrumb (five segments), Quick Open, Command Palette.
4. **Viewers** — Source Viewer, Generated Code Viewer (names corrected per §2.7, three read-only signals).
5. **Environment Editor** — full-surface editor with live `CDI-CONFIG` validation. No wizard.
6. **Diagnostics** — Problems, Output, Properties, Status Bar.
7. **Empty states** for every ABI-blocked panel.

### ⛔ **Not approved yet**
- **Test Editor** — blocked on B-1 and B-2.
- **Run / Results / History / Diff / CBT** — blocked on B-3 (implement the empty states now, the panels when the ABI lands).

### Verdict

> **CONDITIONAL GO.** The architecture, design system and workspace model are sound and internally
> consistent, and the corrections in §2 are fully specified. **Items 1–7 above are approved for WPF
> implementation immediately.** The Test Editor is approved once the rich-stub editor is designed (B-1) and
> the tolerance/tags decision is made (B-2). Full approval — *"Approved for WPF implementation"* without
> qualification — follows automatically once B-1 and B-2 close; no further architectural decisions are
> required for anything else.

**Recommended next milestone: Stage 5.3 — Test Editor & Rich Stub Design**, resolving B-1 and B-2 in one
pass. It is the only design work standing between here and unqualified approval, and it should run in
parallel with the ABI extension so both blockers clear together.
