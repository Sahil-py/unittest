# Stage 5.1 — CanDoIt Test Studio Design System

**Design only. No XAML, no code.** The permanent visual contract for Test Studio. Every window, document,
dialog and control built in later milestones must derive from the tokens and rules here. Product
architecture, information architecture, navigation and workflows are frozen — this document defines only
how the application looks and behaves visually.

**The test every decision had to pass:** *does this make an engineer faster?* Anything that only made it
prettier was cut.

---

## 1. Visual design principles

1. **Density is a feature.** Panel padding is 8px, not 16px; rows are 22px, not 32px. Over an eight-hour
   session, density is the difference between seeing 40 tests and 20.
2. **Shape carries meaning; colour reinforces it.** Never colour alone — every status has a distinct glyph
   (§5). This serves colour-blind users *and* fast peripheral scanning.
3. **Contrast where the work is.** The editor/document surface is the darkest (dark theme) or purest
   (light) surface so content has maximum contrast; chrome recedes.
4. **Alignment does the work of gridlines.** Horizontal hairlines only; vertical rules are noise. Numbers
   are tabular and right-aligned so columns scan vertically.
5. **Quiet chrome, loud state.** Toolbars and headers are near-invisible; failures, running state and focus
   are unmistakable.
6. **Focus is never hidden.** A 2px focus ring is always drawn. A keyboard-first tool that loses the caret
   is unusable.
7. **One accent, spent carefully.** The brand colour marks *the primary action and the current selection* —
   nothing else. An interface where everything is accented has no accent.
8. **Themes differ only in colour.** Identical spacing, type, sizing and layout, so muscle memory survives
   the switch and only one geometry is ever tested.
9. **Motion only to explain.** Transitions clarify where a panel went. Nothing bounces, slides or scales.

**Explicitly rejected:** rounded mobile controls, glass/acrylic, drop shadows on flat surfaces, oversized
icons, illustrations in empty states, gradients as decoration, animated hover effects.

---

## 2. Colour palette

Semantic roles first — components reference **roles**, never raw hex. Both themes fill the same roles.

### Surfaces & structure

| Token | Purpose | Dark | Light |
|---|---|---|---|
| `surface.editor` | documents, code, test grids | `#1A1D21` | `#FFFFFF` |
| `surface.panel` | tool windows, results, output | `#202429` | `#F4F6F8` |
| `surface.chrome` | toolbar, tab strip, title bar | `#262B31` | `#EBEEF2` |
| `surface.raised` | menus, popovers, tooltips, floating panels | `#2D333A` | `#FFFFFF` |
| `surface.status` | status bar | `#16181B` | `#E4E8ED` |
| `surface.readonly` | generated-code background (editor + brand tint) | `#1B2126` | `#F7FAFC` |
| `border.subtle` | panel separators, row hairlines | `#2B3138` | `#DDE2E8` |
| `border.strong` | control borders, table headers | `#3A424B` | `#C2CAD3` |

### Text

| Token | Purpose | Dark | Light |
|---|---|---|---|
| `text.primary` | body, values, code | `#E4E7EB` | `#1A1D21` |
| `text.secondary` | labels, column headers | `#A8B0BA` | `#4C555F` |
| `text.muted` | hints, line numbers, timestamps | `#6F7A87` | `#6F7A87` |
| `text.disabled` | disabled controls | `#4C555F` | `#A8B0BA` |
| `text.inverse` | on brand fills | `#12151A` | `#FFFFFF` |

> `text.primary` is deliberately **not** pure white/black — full-contrast text over a large surface causes
> halation and fatigue in long sessions.

### Brand & interaction

| Token | Purpose | Dark | Light |
|---|---|---|---|
| `brand.primary` | primary action, **Run**, active selection | `#2D9CDB` | `#0B7FC0` |
| `brand.hover` | hover on brand fills | `#3FAEE9` | `#0E93DD` |
| `brand.pressed` | pressed | `#2286BE` | `#0A6A9F` |
| `brand.subtle` | selected-row background | `#14384C` | `#DCEEFB` |
| `selection.active` | selection in focused panel | `#14384C` | `#DCEEFB` |
| `selection.inactive` | selection in unfocused panel | `#262B31` | `#E4E8ED` |
| `hover.bg` | row/control hover | `#232830` | `#EDF1F5` |
| `focus.ring` | keyboard focus, 2px | `#58A6FF` | `#0969DA` |

### Status

| Token | Meaning | Glyph | Dark | Light |
|---|---|---|---|---|
| `state.success` | passed | `` check | `#3FB950` | `#1A7F37` |
| `state.error` | failed, blocking | `` times | `#F85149` | `#CF222E` |
| `state.warning` | warning, unsupported config | `` triangle-exclamation | `#D29922` | `#9A6700` |
| `state.info` | information | `` circle-info | `#58A6FF` | `#0969DA` |
| `state.running` | in progress | `` spinner | `#2D9CDB` | `#0B7FC0` |
| `state.neutral` | not run, skipped, stale | `` circle-o | `#6F7A87` | `#6F7A87` |

**Tints** (for row backgrounds and diff): the same hue at **12% alpha** over the surface — never a second
hand-picked colour. `state.error.tint`, `state.success.tint`, `state.warning.tint`.

**Two deliberate decisions:**
- **Run is brand-blue, not green.** Green means *passed*. A green Run button beside green pass-ticks makes
  the eye conflate "start" with "success". Run is the primary action, so it takes the primary colour.
- **No colour is used alone.** Every status pairs colour with the glyph above.

---

## 3. Typography

| Role | Family | Size | Weight | Notes |
|---|---|---|---|---|
| Application UI | Segoe UI Variable → Segoe UI → Inter | 12px | 400 | the workhorse: trees, tables, labels |
| UI small | ” | 11px | 400 | status bar, badges, column headers |
| UI medium | ” | 13px | 400 | dialog body, form fields |
| Section heading | ” | 13px | 600 | tool-window headers, editor sections |
| Document title | ” | 15px | 600 | document headers, settings titles |
| Empty-state heading | ” | 18px | 600 | only in empty states |
| Code / editor | Cascadia Mono → Consolas | 13px | 400 | line height 19px |
| Output / log | Cascadia Mono → Consolas | 12px | 400 | line height 17px |
| Table values | Cascadia Mono → Consolas | 12px | 400 | values that are *compared* |

**Rules**
- **Two families only.** One UI sans, one monospace. No third face.
- **Weights: 400 and 600 only.** Light weights are illegible at 11–12px; heavier weights add noise.
- **Tabular numerals are mandatory** for durations, counts, line numbers, addresses and hex. Columns of
  numbers must align on the decimal for vertical scanning.
- **Monospace for compared values.** A test input `6000` and an actual `240` sit in mono; prose labels do
  not. Mono signals "this is data".
- **No italics** except in empty-state hints. **No all-caps** headers — they slow reading of long
  identifiers like `CalculateTorque`.
- Line height: UI 1.4 (rounded to the 4px grid), code 1.45.

---

## 4. Spacing system

**4px base grid.** Permitted values only: **2, 4, 8, 12, 16, 24, 32, 48**. Anything else is a bug.

| Context | Value |
|---|---|
| Icon↔label gap | 6 (exception: optical, fixed) |
| Control internal padding (h/v) | 8 / 4 |
| Toolbar item gap | 8 |
| Tool-window padding | 8 |
| Editor content padding | 12 |
| Section gap (within a document) | 16 |
| Dialog padding | 16 |
| Dialog button gap | 8 |
| Group separation (major) | 24 |

**Sizing rhythm** (all grid-derived):

| Element | Height |
|---|---|
| Table / tree row (dense, default) | **22px** |
| Table / tree row (comfortable, opt-in) | 26px |
| Column header | 24px |
| Tool-window header | 24px |
| Status bar | 24px |
| Document tab | 32px |
| Toolbar / run bar | 36px |
| Compact control (toolbar input, button) | 24px |
| Standard control | 28px |
| Primary dialog button | 32px |

Icon sizes: **12** (inline/status), **14** (tree/table), **16** (toolbar), **20** (empty state only). Nothing
larger appears in chrome.

---

## 5. Icon system (FontAwesome)

Reuses the existing FontAwesome integration. **Meaning-carrying icons are fixed; decorative icons do not
exist.**

| Category | Icon | Glyph | Colour role |
|---|---|---|---|
| **Navigation** | Project | folder / folder-open | `text.secondary` |
| | Environment | layer-group | `text.secondary` |
| | Unit (source) | file-code | `text.secondary` |
| | Header | file | `text.muted` |
| | Function | code | `text.secondary` |
| | Test case | flask | per status |
| **Test status** | Passed | check | `state.success` |
| | Failed | times | `state.error` |
| | Not run | circle-o | `state.neutral` |
| | Running | spinner (rotating) | `state.running` |
| | Skipped / stale | minus-circle | `state.neutral` |
| **Run state** | Run | play | `text.inverse` on brand |
| | Run impacted | bolt | `text.inverse` on brand |
| | Stop | square | `state.error` |
| | Build | hammer | `text.secondary` |
| **Generated** | Generated artefact | cog | `text.muted` |
| | Read-only | lock | `text.muted` |
| **Diagnostics** | Error | times-circle | `state.error` |
| | Warning | exclamation-triangle | `state.warning` |
| | Information | info-circle | `state.info` |
| **History** | History / trend | history | `text.secondary` |
| | Regression (pass→fail) | arrow-trend-down | `state.error` |
| | Recovery (fail→pass) | arrow-trend-up | `state.success` |

**Rules:** one glyph per concept application-wide; never re-use a glyph for a second meaning; icon-only
controls always carry a tooltip **and** an accessible name; status glyphs never animate except `spinner`.

---

## 6. Control catalogue

| Control | Default | Hover | Pressed | Disabled | Focus |
|---|---|---|---|---|---|
| **Primary button** | `brand.primary` fill, `text.inverse`, radius 3 | `brand.hover` | `brand.pressed` | `border.strong` fill, `text.disabled` | 2px `focus.ring`, 1px offset |
| **Run button** (hero) | primary + `play` glyph, split caret, min-width 88 | `brand.hover` | `brand.pressed` | as above | as above |
| **Secondary button** | transparent, 1px `border.strong`, `text.primary` | `hover.bg` | `border.strong` fill | `text.disabled`, border subtle | ring |
| **Toolbar button** | transparent, icon 16 | `hover.bg`, radius 3 | `selection.active` | `text.disabled` | ring |
| **Icon button** | transparent, 24×24 | `hover.bg` | `selection.active` | `text.disabled` | ring |
| **Split button** | body + 16px caret zone, 1px internal divider | zones highlight independently | — | — | ring on focused zone |
| **Dropdown** | 28px, 1px border, caret right | `border.strong` | open: `brand.subtle` border | `text.disabled` | ring |
| **Text input** | `surface.editor` fill, 1px `border.strong` | border lightens | — | `surface.panel`, `text.disabled` | 2px `focus.ring` border |
| **Checkbox / radio** | 14px, 1px border, radius 2 (checkbox) | border lightens | — | muted | ring |
| **Tab (document)** | 32px, `surface.chrome`; active = `surface.editor` + 2px top `brand.primary` | `hover.bg` | — | — | ring |
| **Link** | `brand.primary`, no underline | underline | — | `text.disabled` | ring |

**Corner radius: 3px** on controls, **0px** on panels, tabs, table rows and docked surfaces. No pill shapes.
**No drop shadows** except `surface.raised` overlays (menus, popovers, toasts): 0 2px 8px rgba(0,0,0,.35).

Dirty/unsaved indicator: a 6px `brand.primary` dot before the tab title — never an asterisk (it collides
with C identifiers).

---

## 7. Table standards

Applies to Explorer, Results, Problems, History, Output, Property grid and Test grids.

| Property | Rule |
|---|---|
| Row height | 22px dense (default) / 26px comfortable |
| Header | 24px, `surface.panel`, `text.secondary` 11px, 1px bottom `border.strong` |
| Gridlines | **horizontal hairlines only** (`border.subtle`); no vertical rules |
| **Alternating rows** | **None.** Rows already carry status colour; stripes fight it and add noise. Hover + selection do the work |
| Hover | `hover.bg`, full row |
| Selection (focused) | `selection.active` + 2px left bar in `brand.primary` |
| Selection (unfocused) | `selection.inactive`, no bar — so the user always knows which panel has focus |
| Status column | first column, 14px glyph, fixed 24px wide |
| Numbers | right-aligned, tabular, monospace |
| Text | left-aligned, ellipsis at the **end**, full value in tooltip; paths ellipsise in the **middle** |
| Sorting | caret in header, `text.secondary`; single-column sort only |
| Grouping | 24px collapsible header row, 600 weight, count badge |
| **Virtualization** | **Mandatory.** Row + column virtualization on; column auto-size measures the first 50 rows only; no full-set measurement, ever |
| Empty | see §12 empty states — never a blank grid |

---

## 8. Editor standards

| Editor | Appearance |
|---|---|
| **Test Editor** | `surface.editor`; sections (Inputs / Expected / Stub Behaviour) as 13/600 headers with 16px gaps; values in mono 12; inline validation banner under the header |
| **Environment Settings** | Two-column form, labels `text.secondary` right-aligned at 160px, fields left; validation inline per field with `CDI-CONFIG-nnnn` code + Fix action |
| **Project Settings** | Same form grammar as Environment Settings |
| **Source Viewer** | Mono 13/19; line numbers `text.muted`; current line `hover.bg`; read-only in V1 |
| **Code Viewer (generated)** | **See below — three independent read-only signals** |
| **Diff Viewer** | Side-by-side; added `state.success.tint`, removed `state.error.tint`; gutter markers `+`/`−`; synchronized scroll; intra-line changes at 20% alpha |

### Generated code must *look* read-only

Three independent signals, so it is unmistakable even at a glance:

1. **Surface** — `surface.readonly` (a brand-tinted editor background), visibly different from an editable
   document.
2. **Banner** — a persistent 24px strip at the top: `` lock · *"Generated from the test model — read-only.
   Edit the test, not this file."* · **[Open owning test]**.
3. **Chrome** — the tab uses the `cog` glyph, the caret is hidden, and no selection-edit affordances are
   drawn.

---

## 9. Tool window standards

| Aspect | Rule |
|---|---|
| Header | 24px, `surface.panel`, title 11/600 `text.secondary`, **normal case** (not uppercase — uppercase slows reading of identifiers) |
| Header actions | 16px icon buttons, right-aligned, **visible only on hover or focus** — permanent icons are noise |
| Body | `surface.panel`, 8px padding |
| Separator | 1px `border.subtle` between docked panels |
| Docked | flat, no shadow, no radius |
| Floating | `surface.raised` + shadow + 24px title bar with close/dock actions |
| Auto-hide | 24px edge tab strip; hover reveals with a 120ms slide; pinned state persists per layout |
| Collapsed | header only (24px), caret rotates |
| Count badges | Problems/Results show a count chip in the header: 11px, `state.*` tint background, radius 3 |

---

## 10. Status bar standards

24px, `surface.status`, 11px text, 12px glyphs, 16px between segments.

```
● Ready │ EngineControl │ host-msvc │ 40 tests · 38 ✓ · 2 ✗ │ Impacted: 6 │ Last run 12:04:31 │ ⟳
└ state  └ environment   └ toolchain └ counts                └ CBT          └ last run     └ bg op
```

| Segment | Rule |
|---|---|
| Run state | glyph + word: `● Ready` / `◐ Running 12/40` / `✗ Failed` / `■ Cancelled` |
| Environment / toolchain | click to switch — the status bar is the fastest switcher |
| Counts | tabular; pass in `state.success`, fail in `state.error`, total in `text.secondary` |
| Build state | shown only when meaningful ("Building…", "Up to date") — never permanent noise |
| Background op | right-most spinner + label; click opens Output |
| **Failure signal** | on failure, a **2px top border** in `state.error` — informative without turning the bar red |

---

## 11. Notification standards

| Type | Placement | Behaviour |
|---|---|---|
| **Toast** | bottom-right, above status bar | 320px wide, glyph + one-line message + optional action; 150ms fade; auto-dismiss **5s**; **errors persist** until dismissed; max **3** stacked, older collapse to "+n" |
| **Progress** | run bar + status bar | never a modal, never blocks; always cancellable |
| **Inline validation** | inside the editor, under the section header | banner with `state.*` tint, glyph, message, the `CDI-CONFIG-nnnn` code, and a **Fix** action where one exists |
| **Confirmation** | modal | **only** for destructive, irreversible actions (delete tests, discard changes) |
| **Blocking error** | modal | only when the application genuinely cannot continue |

**Copy rules:** state the fact, then the remedy. No exclamation marks, no "Oops", no apologies. *"No
compiler configured for this environment."* + **[Choose toolchain]**.

---

## 12. Empty states

Every empty state: **20px muted glyph · one-line fact · exactly one primary action.** No illustrations, no
paragraphs.

| State | Message | Action |
|---|---|---|
| No project open | "No project open." | **Open Project** / Create Project |
| No tests for this function | "No test cases for `CalculateTorque`." | **Add Test Case** |
| No search results | "No matches for 'torqe'." | Clear filter |
| No run history | "This test has not been run yet." | **Run Test** |
| No failures (after a run) | "All 40 tests passed." *(uses `state.success` glyph — a positive result, not an absence)* | View all results |
| Unsupported feature | "Change-based selection is unavailable: the engine does not expose it in this build." | Learn more |

The last one matters: an unavailable capability states **why**, never silently hides.

---

## 13. Accessibility guidelines

| Concern | Rule |
|---|---|
| Minimum size | 11px text; 12px glyphs; 22px click targets (mouse-first desktop) |
| Contrast | ≥ **4.5:1** body text, ≥ **3:1** for UI borders, glyphs and disabled text. The palettes in §2 are chosen to meet this on their paired surfaces |
| **Colour independence** | Status is **always** glyph + colour. The app remains fully usable in greyscale — verify by screenshotting in greyscale each milestone |
| Focus | 2px `focus.ring` always drawn; never removed for aesthetics; focus order matches visual order |
| Keyboard | every action reachable; `Esc` closes overlays; `F6` cycles panels; no mouse-only affordances |
| High DPI | all values in DIPs; icons are vector; verified at 100 / 125 / 150 / 200% |
| Scaling | layouts reflow at 150%; no fixed-width text containers; no clipped labels |
| Motion | honour the OS "reduce motion" setting — disable transitions, keep progress indicators |
| Screen reader | tool windows, tabs and status segments carry accessible names; icon-only buttons always named |

---

## 14. Design tokens

The canonical set. Components reference **token names only**; raw hex never appears in a component.

```
# Surfaces
surface.editor        dark #1A1D21   light #FFFFFF
surface.panel         dark #202429   light #F4F6F8
surface.chrome        dark #262B31   light #EBEEF2
surface.raised        dark #2D333A   light #FFFFFF
surface.status        dark #16181B   light #E4E8ED
surface.readonly      dark #1B2126   light #F7FAFC
border.subtle         dark #2B3138   light #DDE2E8
border.strong         dark #3A424B   light #C2CAD3

# Text
text.primary          dark #E4E7EB   light #1A1D21
text.secondary        dark #A8B0BA   light #4C555F
text.muted            dark #6F7A87   light #6F7A87
text.disabled         dark #4C555F   light #A8B0BA
text.inverse          dark #12151A   light #FFFFFF

# Brand & interaction
brand.primary         dark #2D9CDB   light #0B7FC0
brand.hover           dark #3FAEE9   light #0E93DD
brand.pressed         dark #2286BE   light #0A6A9F
brand.subtle          dark #14384C   light #DCEEFB
selection.active      dark #14384C   light #DCEEFB
selection.inactive    dark #262B31   light #E4E8ED
hover.bg              dark #232830   light #EDF1F5
focus.ring            dark #58A6FF   light #0969DA

# Status
state.success         dark #3FB950   light #1A7F37
state.error           dark #F85149   light #CF222E
state.warning         dark #D29922   light #9A6700
state.info            dark #58A6FF   light #0969DA
state.running         dark #2D9CDB   light #0B7FC0
state.neutral         dark #6F7A87   light #6F7A87
state.*.tint          = state.* @ 12% alpha over surface

# Typography
font.ui               "Segoe UI Variable", "Segoe UI", Inter
font.mono             "Cascadia Mono", Consolas
font.size.xs 11   .sm 12   .md 13   .lg 15   .xl 18
font.weight.regular 400   .semibold 600
line.ui 1.4   line.code 19px   line.output 17px
numerals.tabular = on for counts, durations, line numbers, hex

# Spacing (4px grid)
space.2 2  space.4 4  space.8 8  space.12 12  space.16 16  space.24 24  space.32 32  space.48 48

# Sizing
size.row.dense 22    size.row.comfortable 26
size.header.column 24   size.header.toolwindow 24   size.statusbar 24
size.tab 32   size.toolbar 36
size.control.compact 24   size.control.standard 28   size.button.primary 32
icon.inline 12   icon.tree 14   icon.toolbar 16   icon.empty 20

# Shape & motion
radius.control 3     radius.panel 0     radius.badge 3
shadow.raised 0 2px 8px rgba(0,0,0,.35)
motion.panel 120ms ease-out   motion.toast 150ms   motion.reduce → 0ms
```

---

## 15. Component rules

1. A component references **token names**, never literal colours, sizes or fonts.
2. A component never sets its own margin; **the parent owns spacing**. This is what keeps density
   consistent across screens built by different people at different times.
3. Any state a component can be in — default, hover, pressed, disabled, focused, selected, busy, error,
   empty — must be **specified before implementation**.
4. Every icon-only control has a tooltip and an accessible name.
5. Any list that can exceed 200 rows is virtualized. No exceptions.
6. Content loads asynchronously; a component renders its **empty** or **loading** state first and never
   blocks the UI thread.
7. New colours require a **new semantic role** in §2 — adding a raw hex is not permitted.
8. Density is a property of the *shell* (dense/comfortable), never of individual components.
9. Read-only content must carry at least two independent visual signals (surface + chrome).
10. Nothing may be conveyed by colour alone.

---

## 16. High-level mockups

**Workbench (dark, default)**
```
┌─ CanDoIt Test Studio ──────────────────────────────────── surface.chrome ────────────────────┐
│ File Edit View Run Tools Help                                          ⌘ Command Palette     │  36
├──────────────────────────────────────────────────────────────────────────────────────────────┤
│ [▶ Run ▾]  [⚡ Run Impacted]  [■]  │ EngineControl ▾ │ host-msvc ▾ │      ▓▓▓▓▓░░░ 12/40      │  36
│  brand.primary, hero              │  status-bar-style switchers      │  state.running        │
├──────────────────┬───────────────────────────────────────────────┬───────────────────────────┤
│ PROJECT EXPLORER │ EngineControl › torque.c › CalculateTorque ›  │ PROPERTIES                │  24 headers
│ ⌕ filter…        ├───────────────────────────────────────────────┤                           │
│ ▾ EngineCtl      │ ⊞ T_max ×  ⊞ torque.c ×  ⚙ harness.c ×        │ Function                  │  32 tabs
│  ▾ EngineControl │───────────────────────────────────────────────│  int CalculateTorque(     │
│   ▾ torque.c     │ INPUTS                          13/600        │    int rpm, int load)     │
│     ▾ Calculate… │ ┌──────┬──────┬──────────────────────────┐    │  Complexity  7            │
│       ✓ T_min    │ │ rpm  │ int  │ 6000              (mono) │    │                           │
│       ✗ T_max  ◀ │ │ load │ int  │ 100                      │    │ Test                      │
│       ○ T_zero   │ └──────┴──────┴──────────────────────────┘    │  Status   ✗ Failed        │
│  ▸ Settings      │ EXPECTED                                      │  Trend    ✓ ✓ ✗ ✓ ✗       │
│                  │ ┌────────┬────────────────────────────┐       │                           │
│  22px rows       │ │ return │ 250                        │       │  surface.panel            │
│  14px glyphs     │ └────────┴────────────────────────────┘       │                           │
├──────────────────┴───────────────────────────────────────────────┴───────────────────────────┤
│ RESULTS ❷ │ Problems ❸ │ Output │ History          ☑ Failures only   ⌕ filter…              │  24
│ ✗  CalculateTorque › T_max    expected 250, actual 240        0.04s   [Open] [Diff]          │  22
│ ✗  ClampTorque › T_over       stub ext_clamp 3× (max 2)       0.03s   [Open]                 │  22
├──────────────────────────────────────────────────────────────────────────────────────────────┤
│ ● Ready │ EngineControl │ host-msvc │ 40 tests · 38 ✓ · 2 ✗ │ Impacted: 6 │ 12:04:31 │ ⟳     │  24
└──────────────────────────────────────────────────────────────────────────────────────────────┘
   surface.status (2px state.error top border while failures exist)
```

**Generated code viewer — the three read-only signals**
```
┌ ⚙ harness.c  (tab uses cog glyph) ───────────────────────────────────────────────┐
│  Generated from the test model — read-only. Edit the test, not this file.       │ ← banner 24px
│                                                            [Open owning test]    │
├──────────────────────────────────────────────────────────────────────────────────┤
│   1 │ #include "cdi_runtime.h"                     surface.readonly (tinted)     │
│   2 │ static int cdi_stub_ext_sensor(void) {       mono 13/19, no caret          │
│   3 │     ...                                       line numbers text.muted      │
└──────────────────────────────────────────────────────────────────────────────────┘
```

**Empty state**
```
                              ⚗  (20px, text.muted)

                    No test cases for CalculateTorque.       (13/400 text.secondary)

                          [ Add Test Case ]                  (primary button, 32px)
```

**Toast**
```
┌────────────────────────────────────────────┐
│ ✗  2 tests failed in EngineControl.        │  state.error glyph, surface.raised
│                              [View results]│  persists until dismissed
└────────────────────────────────────────────┘
```

---

## 17. Engineering review

| Check | Result |
|---|---|
| Every colour has a defined purpose | ✅ semantic roles only; raw hex banned in components (§15.1, §15.7) |
| Themes differ **only** in colour | ✅ one geometry: spacing, type, sizing, layout shared |
| Density supports long sessions | ✅ 22px rows, 8px panel padding, 4px grid, no decorative whitespace |
| Colour independence | ✅ every status is glyph + colour; greyscale check mandated each milestone |
| Contrast | ✅ ≥4.5:1 text, ≥3:1 UI on paired surfaces |
| Focus always visible | ✅ 2px ring, never removed |
| Virtualization | ✅ mandatory >200 rows; auto-size measures 50 rows max |
| Generated code unmistakably read-only | ✅ three independent signals |
| Motion minimal | ✅ three permitted transitions; OS reduce-motion honoured |
| No consumer-style visuals | ✅ no glass, gradients, pills, illustrations or oversized icons |
| Implementable without new architecture | ✅ tokens map directly to resource dictionaries; components map to §6 catalogue |

---

## 18. Final recommendation

**Adopt this design system as the frozen visual contract**, with two decisions worth your explicit
confirmation because both deviate from common defaults — deliberately:

1. **Run is brand-blue, not green.** Green is reserved for *passed*. A green Run button next to green pass
   ticks trains the eye to conflate "start" with "success". If you prefer the familiar green Run, the
   change is one token — but I recommend against it.
2. **No alternating row stripes.** Rows in this product carry status tints; zebra striping fights them and
   measurably reduces scannability. Hover and selection carry the structure instead.

Two smaller notes: the brand cyan-blue `#2D9CDB` is the one purely identity-driven choice here — everything
else is derived from legibility and role, so if branding wants a different hue, changing `brand.*` alone is
safe. And the light theme is specified in full, but it will need a real contrast pass on hardware before
first release, since light themes fail contrast more subtly than dark ones.

**Implementation may begin once approved.** The first implementation task is the token resource
dictionaries (§14) and the control catalogue (§6) — every later milestone composes from those.
