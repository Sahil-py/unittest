# Stage 5 — Test Studio (Desktop Redesign)

**Design only. No implementation, no XAML, no ViewModels.** A new WPF/MVVM desktop application for the
Unit Testing product, consuming the frozen backend (Engine, BuildApi, ABI, History, CBT, Coordinator,
Project/Environment models) without changing it. The existing WinForms UI is treated as a **legacy
reference**: its architecture and layout are not migrated; only workflow *knowledge* is mined from it.

> **Prerequisite that governs the schedule (from the Stage-4 P1 audit).** The native ABI exports only the
> analysis/generation surface (`cdi_engine_*`, `cdi_project_*`). It exports **nothing** for BuildApi,
> History, CBT or the Coordinator. Test Studio's Run, Results, History and CBT experiences are therefore
> **not buildable in any UI technology** until the ABI exposes them (additive; ADR-029 §M1 already
> specifies the shape). Everything from "Build" rightwards in the primary workflow depends on it.

---

## 1. Information architecture

The domain hierarchy is the IA. It is already the user's mental model and the backend's frozen model:

```
Project
└── Environment                     (units + roles, search list, stub policy, toolchain, coverage)
    └── Unit  (source file)
        └── Function
            └── Test Case           (inputs, expected, stub behaviour)
```

Cross-cutting surfaces, each with exactly **one** home:

| Fact | Single home |
|---|---|
| The hierarchy, selection, navigation | **Project Explorer** |
| A test's inputs / expected / stub behaviour | **Test Editor** (document) |
| *Which* functions are stubbed (policy) | **Environment Settings** (document) |
| *What a stub does in one test* (behaviour) | **Test Editor → Stub Behaviour** |
| Generated harness / driver / stub | **Code Viewer** (document, read-only) |
| The current run's outcomes | **Results** (panel) |
| Runs over time, per-test trend | **History** (panel + document) |
| Validation, build errors, unsupported config | **Problems** (panel) |
| Raw build/run log | **Output** (panel) |
| Metadata for the current selection | **Properties** (panel) |

The one duplication trap in this domain — stub *policy* vs stub *behaviour* — is resolved by giving them
different homes, mirroring the backend's own two-level stub model.

---

## 2. Screen inventory

Test Studio is **one window**. There are no MDI children and no wizard sequences. "Screens" are documents
and tool windows inside a single workbench.

**Shell**
- Main Workbench window (menu, run bar, breadcrumb, docked panels, document tabs, status bar)
- Welcome / Start page (recent projects, create, open) — a *document*, not a modal

**Documents** (tabbed, in the centre)
1. **Test Editor** — one function's test cases; the primary work surface
2. **Environment Settings** — units & roles, include paths, defines, toolchain, stub policy
3. **Project Settings** — name, environments, defaults
4. **Code Viewer (read-only)** — generated harness / driver / stub / skeleton
5. **Source Viewer** — the unit under test (read-only in V1; editing belongs to the user's IDE)
6. **Results** — a completed run, as an inspectable document
7. **History** — a test's or environment's run timeline
8. **Diff** — expected vs actual, or run vs run

**Tool windows** (docked)
- Project Explorer · Properties · Problems · Output · Results · History · Run Progress

**Overlays** (non-modal)
- Command Palette (`Ctrl+Shift+P`) · Quick Open (`Ctrl+T`) · Notifications (transient toasts)

**Modals** — reserved for destructive confirmation and OS file pickers only. Environment creation is an
**editor**, not a wizard (see §6).

---

## 3. Navigation model

Four independent ways to reach anything — because engineers navigate differently under different pressure:

1. **Explorer tree** — structural browsing; the default for orientation.
2. **Quick Open (`Ctrl+T`)** — type a function or test name, jump straight there. This is the *primary*
   navigation at scale; a tree is unusable as the main path at 5,000 tests.
3. **Command Palette (`Ctrl+Shift+P`)** — every command, searchable. This is the answer to "discoverability
   without deep menus": the menu bar stays shallow because the palette carries discovery.
4. **Result-driven** — `F8` / `Shift+F8` walk failures; each jumps to the failing test's editor.

**Always know where you are.** A breadcrumb sits above the document area and is *interactive*:
`EngineControl › torque.c › CalculateTorque › T_max`, each segment a dropdown of its siblings — so lateral
movement (next function, next test) costs one click, not a tree traversal.

**Navigation history** — `Alt+←` / `Alt+→` move through visited locations, as in Rider.

**Selection is global and single-sourced.** One "current context" (project → environment → unit → function
→ test) is owned by the shell; Explorer, breadcrumb, Properties, and the run target all observe it. Two
places disagreeing about what is selected is the classic source of "why did it run the wrong test?".

---

## 4. Workspace layout

```
┌─ CanDoIt Test Studio ─────────────────────────────────────────────────────────────────────────┐
│ File  Edit  View  Run  Tools  Help                                    ⌘ Command Palette      │
├───────────────────────────────────────────────────────────────────────────────────────────────┤
│ ▶ Run ▾ │ ⟳ Run Impacted │ ■ Stop │ Env: EngineControl ▾ │ host-msvc ▾ │  ▓▓▓▓▓░░░ 12/40      │
├──────────────────┬─────────────────────────────────────────────────────┬──────────────────────┤
│ PROJECT EXPLORER │ EngineControl › torque.c › CalculateTorque › T_max  │ PROPERTIES           │
│  ⌕ filter…       ├─────────────────────────────────────────────────────┤ Function             │
│                  │ ⊞ T_max ×  ⊞ torque.c ×  ⊙ harness.c (read-only) ×  │  int CalculateTorque │
│ ▾ EngineCtl      ├─────────────────────────────────────────────────────┤   (int rpm,          │
│  ▾ Environments  │ INPUTS                                              │    int load)         │
│   ▾ EngineControl│ ┌────────┬───────┬──────────────────────────────┐   │  Complexity 7        │
│    ▾ torque.c    │ │ rpm    │ int   │ 6000                         │   │  Callees 2           │
│     ▾ Calculate… │ │ load   │ int   │ 100                          │   │                      │
│        ✓ T_min   │ └────────┴───────┴──────────────────────────────┘   │ Test                 │
│        ✗ T_max ◀ │ EXPECTED                                            │  Name    T_max       │
│        ○ T_zero  │ ┌────────────┬─────────────────────────────────┐    │  Status  Failed      │
│     ▸ ClampTorq… │ │ return     │ 250                             │    │  Last    12:04:31    │
│    ▸ limiter.c   │ └────────────┴─────────────────────────────────┘    │  Trend   ✓✓✗✓✗       │
│  ▸ Settings      │ STUB BEHAVIOUR                          [+ Add]     │                      │
│                  │ ┌──────────┬───────────┬───────────────────────┐    │                      │
│                  │ │ ext_sens │ sequence  │ 10, 20, 30            │    │                      │
│                  │ │ ext_clamp│ when arg0 │ =5 → 99   max calls 2 │    │                      │
│                  │ └──────────┴───────────┴───────────────────────┘    │                      │
├──────────────────┴─────────────────────────────────────────────────────┴──────────────────────┤
│ RESULTS (2 failed) │ Problems (3) │ Output │ History        ☑ Failures only   ⌕ filter…      │
│ ✗ CalculateTorque › T_max     expected 250, actual 240          0.04s   [Open] [Diff]        │
│ ✗ ClampTorque › T_over        stub ext_clamp called 3× (max 2)  0.03s   [Open]               │
├───────────────────────────────────────────────────────────────────────────────────────────────┤
│ ● Ready │ EngineControl │ host-msvc │ 40 tests · 38 ✓ · 2 ✗ │ Impacted: 6 │ Last run 12:04:31│
└───────────────────────────────────────────────────────────────────────────────────────────────┘
```

**Regions and why they are where they are**
- **Run bar (top, always visible).** Fast feedback is the product's core value, so the run control is never
  more than one glance away and never hidden in a menu. It also carries the *run target* and *toolchain*, so
  "what will happen if I press Run" is answerable without clicking.
- **Explorer (left, collapsible).** Orientation, not the primary navigation at scale.
- **Documents (centre, dominant).** The largest region — this is where work happens.
- **Properties (right, collapsible).** Context for the selection; collapses to widen the workspace.
- **Bottom dock (Results / Problems / Output / History).** Results share space with Problems because the
  fix loop moves between them constantly.
- **Status bar.** Ambient truth: environment, toolchain, counts, impacted count, last run.

Panels support **dock / float / auto-hide / tabbed documents / layout persistence** from the docking
framework; no custom layout engine. Two presets ship: **Authoring** (Explorer + Editor wide) and
**Diagnosing** (Results + Output tall) — switchable, because the two modes want different geometry.

---

## 5. User journey

The primary workflow, with the cost of each step:

**Open project** — Welcome page → recent project (1 click). Explorer populates; last-open documents restore.

**Select environment** — either the Explorer or the run bar's environment selector. The chosen environment
becomes the ambient context; everything downstream (run target, status bar) follows it.

**Select unit → function** — Explorer, or `Ctrl+T` and type `CalcTor`. Functions show a test-count badge and
a status glyph, so "what still has no tests" is visible without opening anything.

**Edit tests** — selecting a function opens its **Test Editor**: all its test cases in one dense grid, not
one-case-per-screen. Add a case (`Ctrl+N`), duplicate a case (`Ctrl+D`) — duplication is the real authoring
pattern for boundary sets. Edits are model edits; nothing mentions rebuilding.

**Build** — usually *never pressed*. Run builds when needed. An explicit **Build** exists for pre-warming
and for checking that an environment compiles at all; when nothing changed it reports "up to date" rather
than pretending to work.

**Run** — `F5` runs the current context (test / function / unit / environment, per the run-target selector);
`Ctrl+F5` runs the whole environment; **Run Impacted** runs the CBT selection. Progress streams per test.
Cancellation is always available and keeps partial results.

**Review results** — the bottom dock switches to Results, **failures first**, with counts in the tab.

**Investigate** — click a failure (or `F8`) → its Test Editor opens with an inline failure banner: expected
vs actual, stub call counts, and links to *Diff*, *Output*, and *History*. The question "did this ever
pass?" is answered by the trend sparkline in Properties without leaving the editor.

**Fix → repeat** — edit the value, `F5`. Because stub configuration is data (M6) and the build is cached,
the re-run is the fast path the product is built around.

---

## 6. UX decisions

Each is a deliberate call, with the reason it beats the obvious alternative.

1. **Environment creation is an editor, not a wizard.** A wizard forces a linear order onto genuinely
   interdependent choices (include paths depend on what parsing reveals), and it hides the whole picture at
   the moment the user most needs it. The Environment Settings document shows every field at once with
   **live validation** (backend `CDI-CONFIG-…` results inline). *Avoids: wizard-heavy workflows.*
2. **Build is implicit; Run is the verb.** Surfacing a build step contradicts "hide the machinery" and
   invites the user to manage caching. Build remains available but is not on the primary path.
3. **Generated code is read-only, and visibly so.** A distinct tab glyph plus a banner ("Generated from the
   test model — edit the test, not this file") with a link to the owning test. Read-only is enforced by the
   document type, not by a flag.
4. **Failures are first-class.** Results default to failures-only; `F8` walks them; the tab shows the count.
   The tool's job in the fix loop is to remove clicks between "something failed" and "I'm looking at why".
5. **High density, monospace values.** Compact rows, tabular numerals, monospace for values and identifiers.
   Engineers compare values vertically; decorative spacing is actively harmful. *Avoids: decorative visuals.*
6. **Command palette instead of deep menus.** The menu bar stays two levels deep; everything is reachable by
   name in the palette. *Avoids: deep hierarchies, hidden functionality.*
7. **One command, one definition.** Every action is a command object bound to menu, toolbar, palette,
   context menu and shortcut. Enabled-state is computed once. *Avoids: duplicated commands.*
8. **Non-modal by default.** Long operations run in the workbench with progress and cancel. Modals are
   reserved for destructive confirmation. *Avoids: unnecessary modal dialogs.*
9. **Explain, never fail silently.** Build failures show the real compiler output; unsupported stub
   overrides (the known engine gap) appear in Problems with the reason. Hiding machinery must not mean
   hiding meaning.
10. **Ambient context, never hidden state.** The run bar always states what will run and with which
    toolchain. "Which tests did that actually execute?" must never require a guess.
11. **Keyboard-complete.** Every primary action has a shortcut; the full loop (navigate → edit → run →
    next failure) is achievable without the mouse.
12. **Dark theme default, light supported.** Engineering tools are used for long sessions; both must be
    first-class from day one, not retrofitted.

---

## 7. Component inventory

**Shell**: WorkbenchWindow · DockManager host · MenuBar · RunBar · Breadcrumb · StatusBar ·
CommandPalette · QuickOpen · NotificationHost

**Navigation**: VirtualizedTreeView (lazy children, icons, context menus, drag/drop-ready) · FilterBox ·
NavigationHistory

**Documents**: DocumentHost (tabs) · TestEditor · EnvironmentSettingsEditor · ProjectSettingsEditor ·
CodeViewer (read-only) · ResultsDocument · HistoryDocument · DiffViewer

**Editing**: TestCaseGrid (virtualized, inline edit) · InputValueEditor (type-aware) ·
ExpectedValueEditor · StubBehaviourEditor (single / sequence / by-argument / bounds / order) ·
ValidationBanner

**Diagnostics**: ResultsGrid · ProblemsList (Info/Warning/Error, navigable) · OutputConsole (virtualized,
filterable) · RunProgressPanel · TrendSparkline

**Primitives**: PropertyInspector · SearchBox · Toast · ProgressOverlay · EmptyStatePanel · IconGlyph

**Services (MVVM-side, no UI types)**: DocumentService · NavigationService · CommandService ·
DialogService · NotificationService · LayoutService · SettingsService · **BackendGateway** (the single door
to BuildApi/History/CBT/Coordinator) · RunCoordinator · SelectionContext

---

## 8. Recommended WPF libraries

All permissively licensed; no paid control suites (licensing cost and lock-in are not justified here).

| Need | Recommendation | Why |
|---|---|---|
| MVVM | **CommunityToolkit.Mvvm** | Source-generated observables/commands; almost no ceremony and no framework lock-in. Prism/ReactiveUI bring more concepts than this app needs. |
| DI / bootstrap | **Microsoft.Extensions.DependencyInjection + Hosting** | The modern .NET standard; gives configuration, logging and lifetime for free. |
| Docking | **AvalonDock (Dirkster.AvalonDock)** | The mature WPF docking option with built-in layout persistence — dock/float/auto-hide/tabbed are required and are expensive to build. |
| Code display | **AvalonEdit** | Proven (SharpDevelop/ILSpy), handles large files, syntax highlighting and folding. Used **read-only** for generated code and source. |
| Diff | **DiffPlex** | Small, focused, MIT; pairs with AvalonEdit for the Diff document. |
| Theming | **WPF-UI** *or* hand-rolled resource dictionaries | WPF-UI gives a modern Fluent baseline cheaply. If exact density control matters more than fashion, hand-rolled dictionaries remain viable — this is the one decision worth prototyping both ways. |
| Icons | **Reuse the existing FontAwesome integration** | Already mapped and understood; a new icon set is churn with no user benefit. |
| Grids | **WPF DataGrid** (virtualization on) | Adequate to ~10k rows with virtualization and no default grouping. Revisit only against a measured bottleneck. |
| Logging | **Serilog** | Structured, rolling files, for support diagnostics (distinct from the user-facing Output panel). |
| Tests | **xUnit** + ViewModel tests | MVVM's payoff: run/selection/results logic is testable with no UI and no backend. |

---

## 9. Migration strategy

**Greenfield, coexisting — not an in-place port.**

- Test Studio is a **new WPF application**. The existing WinForms application keeps the CAN/automotive
  tooling (DBC, CDD, XCP, calibration, measurement, diagnostics), which is a different product area and must
  not be rewritten as collateral damage.
- **Carry over (genuinely valuable, backend-agnostic C#):** the P1 workspace/project model and its
  persistence — the `.cdiproj` format, the intent-vs-derived split with `.candoit/` git-ignored, atomic
  writes, and toolchain-profile-not-path; the FontAwesome glyph mapping; and two *patterns* worth keeping:
  a WinForms-free service layer, and honest capability reporting (a gateway that says *why* something is
  unavailable rather than failing on click).
- **Discard:** all WinForms forms and layout, the Guna.UI2 dependency, ad-hoc menu construction, and the
  folder-based `WorkspaceRoot` model (superseded by Project → Environment).
- **Mine, don't migrate:** the legacy `WorkspaceForm` encodes real workflow knowledge (build artefacts are
  not tabs; analysis is a deliberate, slow, cancellable step; never fake an unimplemented action). Those
  *ideas* survive; the code does not.

**Sequence**
1. **ABI extension (prerequisite, native, additive):** export BuildApi, History, CBT, Coordinator — opaque
   session handles, progress callback, cancellation flag, Product-safe results. Nothing downstream of
   "Build" is possible before this.
2. Shell + services + docking + command palette + settings/layout persistence.
3. Project Explorer (virtualized) + Environment Settings editor.
4. Test Editor + Stub Behaviour editor.
5. Run experience + Results + Problems + Output. *(Requires step 1.)*
6. History + Diff + trends. *(Requires step 1.)*

**Cutover:** Test Studio ships when steps 2–5 are complete; the WinForms unit-testing area is then retired
(its `_legacy_ui` folder can go immediately — it is already superseded).

---

## 10. Risks

| Risk | Severity | Mitigation |
|---|---|---|
| **ABI gap blocks Run/Results/History/CBT** | **High** | Schedule the additive ABI extension first; it is the critical path. Steps 2–4 can proceed in parallel on analysis-only capabilities. |
| Rewrite loses validated workflows | High | Mine the legacy UI for workflow knowledge deliberately (§9); treat it as a requirements source, not dead code. |
| Grid/tree performance at 5–10k tests | Medium | Virtualization mandatory from day one; no default grouping/sorting on large sets; measure with a synthetic 10k-test project early. |
| Large generated files in the viewer | Medium | Read-only; disable syntax highlighting above a size threshold; never load on the UI thread. |
| Two applications to maintain | Medium | Accepted deliberately: rewriting the CAN suite would be far costlier. Share only the interop assembly. |
| WPF/MVVM team familiarity | Medium | CommunityToolkit keeps the pattern small; avoid ReactiveUI-style complexity. |
| Over-abstraction ("services for everything") | Medium | Services are introduced when a second consumer appears, not speculatively. |
| Theming/density drift | Low | One resource dictionary owns spacing and type scale; components never hard-code colours. |

---

## 11. Future extensibility

Each attaches to an existing concept — none requires a new architectural idea:

| Future capability | Attaches as |
|---|---|
| Coverage visualisation | A document type + an Explorer badge + a Results column |
| Requirements traceability | A tool window + a Test Editor section (the model already carries requirement links) |
| Parallel execution | Inside RunCoordinator; the progress/cancellation contract is unchanged |
| Force-Real / selective linkage | Environment Settings (stub policy already lives there) |
| CI / headless | A second host over the same services; the ViewModel layer is already UI-free |
| Remote execution | A BackendGateway implementation; nothing above it changes |
| Mutation testing | A run mode + a Results view |
| AI assistance | A tool window plus commands; never a new navigation model |
| Plugins | The service layer is the seam; the mechanism stays deferred until a real need exists |

---

## 12. Additional wireframes

**Test Editor — failure state (the fix loop)**
```
 EngineControl › torque.c › CalculateTorque › T_max                          ✗ Failed  0.04s
┌──────────────────────────────────────────────────────────────────────────────────────────┐
│ ⚠ FAILED   expected return 250, actual 240        [Diff] [Output] [History] [Next ✗ F8]  │
├──────────────────────────────────────────────────────────────────────────────────────────┤
│ INPUTS                                    │ STUB BEHAVIOUR                    [+ Add]    │
│ ┌──────┬──────┬─────────────────────────┐ │ ┌──────────┬──────────┬───────────────────┐  │
│ │ rpm  │ int  │ 6000                    │ │ │ ext_sens │ sequence │ 10, 20, 30        │  │
│ │ load │ int  │ 100                     │ │ │ ext_clamp│ single   │ 5     calls 1..2  │  │
│ └──────┴──────┴─────────────────────────┘ │ └──────────┴──────────┴───────────────────┘  │
│ EXPECTED                                  │ OBSERVED (last run)                          │
│ ┌────────┬────────────────────────────┐   │  ext_sens  called 3×   ext_clamp called 1×   │
│ │ return │ 250                        │   │                                              │
│ └────────┴────────────────────────────┘   │                                              │
└──────────────────────────────────────────────────────────────────────────────────────────┘
```

**Stub Behaviour editor (progressive disclosure)**
```
┌ ext_sensor ──────────────────────────────────────────────────────────────┐
│ Returns:  ( ) single value   (•) sequence   ( ) by argument              │
│           ┌───────────────────────────────────────────────┐             │
│           │ 10 → 20 → 30        [+]                        │             │
│           └───────────────────────────────────────────────┘             │
│ ▸ Expectations   (call count 1..2 · order: after ext_init)               │
└──────────────────────────────────────────────────────────────────────────┘
   Simple case is one field. Sequences, argument rules and expectations are
   one disclosure deeper — present, never in the way.
```

**Environment Settings — live validation, no wizard**
```
┌ EngineControl ───────────────────────────────────────────────────────────┐
│ Units                                     Toolchain                      │
│ ┌────────────┬──────────────┐             host-msvc            ▾         │
│ │ torque.c   │ Unit under…▾ │             Coverage    (V1: hidden)       │
│ │ limiter.c  │ Unit under…▾ │                                            │
│ │ hal.c      │ Stubbed    ▾ │             Include paths          [+]     │
│ └────────────┴──────────────┘             ┌──────────────────────────┐   │
│ Preprocessor defines        [+]           │ ../inc                   │   │
│ ┌──────────────────────────┐              │ ../hal/inc               │   │
│ │ TARGET=TC33A             │              └──────────────────────────┘   │
│ └──────────────────────────┘                                             │
├──────────────────────────────────────────────────────────────────────────┤
│ ⚠ CDI-CONFIG-0013  No compiler configured for this environment.  [Fix]   │
└──────────────────────────────────────────────────────────────────────────┘
```

**Command palette**
```
┌ ⌘ ────────────────────────────────────────────────────────┐
│ run imp▌                                                  │
├───────────────────────────────────────────────────────────┤
│ ▶ Run Impacted Tests                       Ctrl+Shift+F5  │
│ ▶ Run Failed Tests From Last Run                          │
│ ▶ Preview Impacted Selection…                             │
│ ⚙ Run: Change Selection Policy…                           │
└───────────────────────────────────────────────────────────┘
```

**Results panel**
```
 RESULTS  40 tests · 38 ✓ · 2 ✗ · 0.9s        ☑ Failures only   ⌕ torque
┌────┬──────────────────────────────┬──────────────────────────────┬───────┬──────────────┐
│ ✗  │ CalculateTorque › T_max      │ expected 250, actual 240     │ 0.04s │ [Open][Diff] │
│ ✗  │ ClampTorque › T_over         │ stub ext_clamp 3× (max 2)    │ 0.03s │ [Open]       │
└────┴──────────────────────────────┴──────────────────────────────┴───────┴──────────────┘
```

---

## Summary

Test Studio is a single-window, keyboard-complete engineering workbench whose IA *is* the frozen domain
model, whose primary navigation is search rather than tree-walking, and whose centre of gravity is the
**edit → run → inspect failure → fix** loop. It consumes the backend unchanged, hides the machinery while
surfacing every diagnostic, and keeps generated code structurally read-only.

**The schedule is governed by one external fact:** everything from *Build* rightwards requires the additive
ABI extension. That work should start first and in parallel with the shell.

**Design only — nothing implemented.**
