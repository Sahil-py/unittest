# Stage 8.1 — UX Contract & Navigation Specification (Frozen)

The implementation contract derived from the approved Stage 8 philosophy. This is to the user
experience what an API contract is to code: **every future screen, pane, document and workflow
must conform, without interpretation.**

Where this document and any other disagree, **this document wins**.

**Specification only. No code.**

---

## 1. UX Contract

### 1.1 The four frozen principles

| # | Principle |
|---|---|
| P1 | **Stable Frame, Fluid Documents** |
| P2 | **Adapt activation, never geometry** |
| P3 | **Tool panes are user-owned** — the application never docks, resizes, hides, shows or rearranges them automatically |
| P4 | **Documents represent work; panes represent tools** — never confuse the two |

### 1.2 The frame

The frame has exactly three parts. Only the middle is furniture.

| Part | Contents | User-movable |
|---|---|---|
| **Chrome** | Title bar, command bar, run bar, status bar, **panel strip** | No — fixed by design |
| **Furniture** | The five tool panes (§4) | Yes — fully |
| **Document well** | Centre region hosting documents | Splitter only |

The **panel strip** is chrome, not furniture: a fixed edge strip listing hidden panes as
one-click restore chips. It is the reason auto-restore is unnecessary (Stage 8 §8) and it may
never itself be hidden.

### 1.3 Categorisation test

When adding any future surface, apply in order:

1. Does it answer *"where am I / what happened?"* and stay useful across many tasks → **Furniture**
2. Does it represent *a thing being worked on or read*, with a beginning and an end → **Document**
3. Is it a transient message about an action just taken → **Notification / status**, neither

A surface may never be both. If it seems to be both, it is a document with a status-bar summary.

---

## 2. Furniture Specification

### 2.1 The complete list — this is the minimum AND the maximum

| Pane | Edge | Default | Answers | Content lifetime |
|---|---|---|---|---|
| **Project Explorer** | Left, 300px | Visible | "Where am I in the project?" | Whole session |
| **Properties** | Right, 320px | Visible | "What is this thing I selected?" | Follows selection |
| **Results** | Bottom, 220px, **active tab** | Visible | "What happened to my tests in the last run?" | Last run |
| **Output** | Bottom, tabbed | Visible | "What did the tool just do?" | Append-only, session |
| **Problems** | Bottom, tabbed | Visible | "What is wrong before I run?" | Continuous validation |

**Five panes. Nothing else becomes permanent furniture.**

### 2.2 Explicitly rejected as furniture

| Candidate | Why it is not furniture |
|---|---|
| Source Viewer | High-value but **bursty** — a document (Stage 8 §3.1) |
| Coverage, History, Execution Summary | Reports with a beginning and end — documents |
| Test Editor | The work itself — a document |
| Search results | Deferred; if added, must justify against §1.3 |

### 2.3 The one weak member, stated honestly

**Properties is the weakest of the five.** During authoring, the Test Editor document already
shows inputs, expected values and stubs; Properties adds identity and last-result metadata. It
earns its place because failure investigation genuinely wants "when did this last pass?" without
leaving the editor — but if 320px is ever contested, **Properties is the first pane to become
auto-hidden by factory default.** Recorded so that decision is not re-litigated from scratch.

### 2.4 Bottom-group responsibilities — no overlap permitted

Each answers a **different question**. Any feature that blurs these boundaries is a contract
violation.

| Surface | Question | Scope | Granularity | Lifetime |
|---|---|---|---|---|
| **Output** | "What did the *tool* do?" | Tool activity: load, analyse, build, save, layout | Chronological lines | Session, append-only |
| **Problems** | "What is wrong *before* running?" | Static validation: `CDI-CONFIG-*`, `CDI-TEST-*`, `CDI-STUB-*` | One row per diagnostic, navigable | Recomputed continuously |
| **Results** | "What happened *in the last run*?" | Per-test outcomes | One row per test | Replaced each run |
| **Execution Summary** *(document)* | "How did this run go *overall*, vs before?" | Aggregates, comparison, export | One report per run | Kept until closed |

**Rules:** Output never contains per-test results. Results never contains validation errors.
Problems never contains run outcomes. Execution Summary is never a pane.

---

## 3. Document Specification

### 3.1 Preview vs Pinned — the deciding rule

> **Preview is for BROWSING. Pinned is for WORKING.**
>
> A document opened to *read while deciding* is a preview and is reused.
> A document opened to *work on, or deliberately named by the user*, is pinned.

Mechanics (VS Code model):

- **Single click / arrow-key selection in a list** → preview (italic tab), **reuses the preview slot**
- **Double-click / Enter / an explicit "Open X" command** → pinned
- **Any edit promotes preview → pinned immediately**
- **At most one preview tab exists at any time**
- Pinned documents are **never** reused or replaced

### 3.2 Document catalogue

`Availability`: **Now** = buildable today · **0a/0b** = gated on the ABI phase (Stage 7.1).

| Document | Purpose | Open action | Preview? | Reuse | Close | Reopen | Availability |
|---|---|---|---|---|---|---|---|
| **Welcome** | Entry point with no project | Launch; Close Project | No — pinned | **Singleton** | Closeable | View ▸ Welcome | Now |
| **Project Overview** | "What is in this project?" | Open Project | No — pinned | **Singleton per project** | Closeable | Explorer ▸ project node | Now |
| **Test Editor** | Author a function's tests | Double-click Function/Test | No — pinned | **One per function** | Prompts if dirty | Re-activate same function | **0a** |
| **Function Source** | Read the CUT | Go to Source; double-click in source context | **Yes** | One per file; preview slot reused | Closeable | Same action | Now |
| **Generated Harness** | Inspect generated C | Explorer ▸ View Generated | **Yes** | One per unit | Closeable | Same action | Now |
| **Generated Driver** | Inspect generated driver | Explorer ▸ View Generated | **Yes** | One per unit | Closeable | Same action | **0a** |
| **Generated Stub** | Inspect generated stubs | Explorer ▸ View Generated | **Yes** | One per unit | Closeable | Same action | Now |
| **Diff Viewer** | Expected vs actual; run vs run | Failure banner ▸ Diff | No — pinned | One per comparison | Closeable | Same action | **0b** |
| **Execution Summary** | Whole-run report | Run completes ▸ open from Results | No — pinned | One per run id | Closeable | History | **0b** |
| **Coverage Report** | Coverage for a unit/run | Explicit command | No — pinned | One per scope | Closeable | Same action | **Not scheduled** |
| **History** | A test's or project's run timeline | Properties ▸ History; Explorer context | No — pinned | One per subject | Closeable | Same action | **0b** |
| **Documentation** | Product help | Help ▸ Documentation | No — pinned | **Singleton** | Closeable | Same action | Deferred |

### 3.3 Preview applicability — the four you asked about

| Document | Preview? | Reasoning |
|---|---|---|
| **Function Source** | **Yes** | The canonical browse case — an engineer scans many functions while orienting. Without preview, ten minutes of browsing leaves thirty tabs |
| **Generated Harness / Driver / Stub** | **Yes** | Glanced at to confirm generation, rarely kept. Read-only, so the edit-promotes rule never fires |
| **Diff Viewer** | **No** | Always opened by a *deliberate* comparison action, and must survive while the engineer switches to the editor to fix the value. A reused diff tab would vanish mid-investigation |
| **Documentation** | **No** | Kept open *alongside* work by definition. Reuse would defeat its purpose |

---

## 4. Navigation Contract

The authoritative action table. **Blank means "no change" and is binding** — a blank cell forbids
the behaviour, it does not leave it open.

| Action | Pane activated | Document | New doc? | Uses preview | Output log | Status bar |
|---|---|---|---|---|---|---|
| **Open Project** | Explorer (focus) | Project Overview | Yes | No | `Opened project 'X'` | `Opened X` |
| **Open Sample Project** | Explorer (focus) | Project Overview | Yes | No | `Opened project 'Sample'` | `Opened Sample` |
| **Open Recent** | Explorer (focus) | Project Overview | Yes | No | `Opened project 'X'` | `Opened X` |
| **Close Project** | — | All project docs close; Welcome opens | Yes | No | `Closed project 'X'` | `No project open` |
| **Select node** (single click / arrows) | — | — | **No** | — | — | — |
| **Select Test** | — | — | **No** | — | — | — |
| **Double-click Function** | — | Test Editor | Yes (or activate existing) | No — pinned | — | — |
| **Double-click Test** | — | Test Editor, that case focused | Activate existing | No — pinned | — | — |
| **Go to Source** | — | Function Source | Yes | **Yes** | — | — |
| **View Generated** | — | Generated Harness/Stub | Yes | **Yes** | — | — |
| **Run / Run All** | Results — **only if already visible** | Focused document unchanged | No | — | `Run started (N tests)` | `Running… n/N`, then counts |
| **Run completes (any failures)** | Results (activate tab if visible) | — | No | — | `Run finished: N tests, F failed` | `N tests · P ✓ · F ✗` |
| **Click failed result / F8** | — | **Test Editor** (not Source) | Activate or open | No — pinned | — | — |
| **Jump to Source** (from failure banner) | — | Function Source | Yes | **Yes** | — | — |
| **Compare Results / Diff** | — | Diff Viewer | Yes | No — pinned | — | — |
| **Open History** | — | History | Yes | No — pinned | — | — |
| **Open Coverage** | — | Coverage Report | Yes | No — pinned | — | — |
| **Reset Layout** | — | — | No | — | `Layout reset to factory` | — |
| **Toggle pane** (View menu / panel strip) | Target pane shown/hidden | — | No | — | `Pane 'X' shown/hidden` | — |
| **Validation changes** | — | — | No | — | — | Problems badge count |

### 4.1 Binding consequences of the table

1. **Selection never opens a document.** Only activation (double-click / Enter / a named command) opens.
2. **A run never opens a document** and never steals focus from the focused document. A green run leaves the engineer exactly where they were.
3. **A failure jump opens the Test Editor, never Source.** The test explains the failure; source merely helps understand it. Source remains one keystroke away.
4. **Results activates only if already visible.** If hidden, the outcome reaches the user via the status bar and the panel-strip badge — the pane is never forced open (Stage 8 §2).

---

## 5. Document Lifecycle Specification

Deterministic, in order. Implementations may not add states.

| State | Trigger | Required behaviour |
|---|---|---|
| **Created** | An open action whose `DocumentId` is not already open | Instantiate; render **loading state first**; load content off the UI thread |
| **Activated** | Open action on an **already-open** `DocumentId`; tab click; navigation | **Activate, never duplicate.** Identity is `DocumentId` (kind + subject) with value equality |
| **Preview → Pinned** | Double-click, Enter, explicit open, or **any edit** | Tab loses italic; slot is released; document is no longer reusable |
| **Saved** | Explicit save; only for editable documents (Test Editor) | Read-only documents have no save path and may not expose one |
| **Closed** | User close; project close; preview slot reuse | If dirty → prompt Save / Discard / Cancel. Cancel aborts the close |
| **Reopened** | Same open action after close | A **fresh** document; no state carries over except persisted pins (§6) |
| **Disposed** | Immediately after close completes | **Unsubscribe every event, release content.** Non-optional — this is the Stage 7 (W1) leak |

**Invariants:** one preview slot maximum; `DocumentId` collisions are impossible (activate
instead); a closed document is disposed within the same UI operation; closing the project closes
all project-scoped documents and disposes them.

---

## 6. Workspace Persistence Specification

Two distinct categories. **Never mix them in one file.**

### 6.1 Workspace state — persisted

| Item | Scope | Store |
|---|---|---|
| Pane sizes, dock positions, float/auto-hide state | Per project | `layout.xml` |
| Hidden panes | Per project | `layout.xml` |
| Active workspace profile | Per project | `layout.xml` |
| Bottom-group selected tab | Per project | `layout.xml` |
| **Pinned** documents (identities only) | Per project | `layout.xml` |
| Window size, position, maximised | Global | `settings.json` |
| Theme | Global | `settings.json` |
| Recent projects (MRU) | Global | `settings.json` |

### 6.2 Session state — NOT persisted

Preview document · scroll positions · Explorer selection · expanded tree nodes · Properties
contents · Results contents · Output buffer · transient status text · in-flight progress.

**Rationale:** session state describes *a moment of work*; restoring it fabricates a context the
engineer has already left. Restoring a stale scroll position into a changed file is worse than
starting clean.

### 6.3 Restore rules

1. Restore workspace state **before** the first document opens.
2. Pinned documents restore **only if their subject still resolves** (the function still exists). Unresolvable pins are dropped silently with **one Output line each**.
3. Corrupt layout → **factory layout**, one Output warning, never a crash.
4. Layout written by a newer schema → factory layout, file left untouched.
5. A restored window placement that no longer intersects the virtual screen → centre on the primary monitor.

---

## 7. Workspace Profiles — recommendation: **defer beyond Default to post-V1**

You asked whether profiles belong in V1. **My recommendation is no**, and I would cut the four
currently implemented down to one.

**Reasoning:**
1. With a stable frame and only five panes, "Authoring" vs "Execution" differs *only in which panes are hidden* — a difference the View menu and panel strip already deliver in one click.
2. Four presets that merely toggle visibility create **an illusion of depth that is not there**. This project has consistently rejected surfaces that promise more than they do.
3. Each profile is a persistence surface, a migration surface and a support surface, permanently.
4. Profiles become genuinely valuable when there are **document-layout differences** (side-by-side source and test, a dedicated diff arrangement) — which requires document splitting, not yet designed.

**Contract:** the profile *mechanism* is specified here and the frame supports it. **V1 ships
`Default` only.** Additional profiles require evidence from real use — a named workflow that
cannot be reached in one click today.

---

## 8. UX Invariants — non-negotiable

Violating any of these is a defect, not a design choice.

**Frame**
1. Source is always a document, never a pane.
2. Explorer, Properties, Output, Results and Problems are always furniture, never documents.
3. Output is never a document; Execution Summary is never a pane.
4. The application never docks, resizes, moves, shows, hides or auto-hides a pane automatically.
5. The panel strip is always present and can never be hidden.
6. Every hidden pane is restorable in one click without using the menu.

**Documents**
7. Selecting does not open. Double-click, Enter or a named command opens.
8. At most one preview document exists at a time.
9. Preview documents are reused; pinned documents are never reused.
10. Any edit promotes a preview to pinned.
11. Opening an already-open document activates it; duplicates are impossible.
12. Generated code is always read-only and exposes no save path.
13. Every closed document is disposed and unsubscribed in the same operation.

**Behaviour**
14. A run never opens a document and never steals focus.
15. A failure jump opens the Test Editor, not Source.
16. A pane is never force-shown to deliver information; the status bar and panel strip carry it instead.
17. No expected failure is reported by a modal dialog.
18. No surface displays a capability the engine cannot perform; unavailable capabilities state **why**.

---

## 9. Welcome Document

Requires no project. Fixed content:

| Element | Availability |
|---|---|
| **Open Project** (primary action) | Now |
| **Open Sample Project** | Now |
| **Recent Projects** — list, click to open | Now |
| **Documentation** link | Deferred — omitted until it resolves somewhere real |
| Recent Activity | **0b** — absent until History exists; not shown as an empty section |

Welcome is a **singleton pinned document**, closeable, reopened via View ▸ Welcome, and
reappears automatically when the project closes.

---

## 10. Project Overview Document

Only engine-supported information. **No speculative metrics.**

| Section | Content | Availability |
|---|---|---|
| Identity | Name, path, schema version | Now |
| Structure | Environments, units, functions, test counts | Now |
| Configuration | Toolchain, include paths, defines, stub policy | Now |
| Validation | Count of Problems by severity, linking to the pane | Now |
| Last Execution | Timestamp, pass/fail counts, duration | **0b** |
| Recent Activity | Last runs | **0b** |

**Explicitly excluded:** coverage percentage, "project health" score, quality grades, trend
predictions. Sections that are unavailable are **absent**, never shown empty — an empty
"Coverage: —" implies a feature that does not exist.

---

## 11. Failure Workflow (normative)

```
Run  →  Results tab activates (if visible); status bar shows N · P ✓ · F ✗
  ↓     F8 or click a failure
Test Editor opens/activates — failure banner: expected vs actual, stub counts
  ↓     [Diff] [Output] [Source] links; Properties shows last-result trend
Function Source (preview) if the engineer chooses Go to Source
  ↓     edit the value in the Test Editor  →  F5
Re-run  →  F8 to the next failure
```

**Contract:** across this entire loop the frame geometry is byte-identical. Only document tabs,
the active bottom tab, focus and the status bar change. An engineer who has memorised their
layout never has to re-acquire it while debugging.

---

## 12. Open Questions

Genuinely unresolved; each needs a decision before the affected feature is built.

| # | Question | Blocks | My lean |
|---|---|---|---|
| Q1 | Should the document well support **splitting** (source beside test)? | Profiles beyond Default; the "compare" workflow | Yes, post-V1 — it is the strongest argument for real profiles |
| Q2 | When a run's Execution Summary opens, does it **steal activation** from the focused document? | Execution Summary (0b) | **No** — offer it from Results; auto-activating breaks invariant 14 |
| Q3 | Does the Test Editor prompt on close, or **autosave**? | Test Editor (0a) | Prompt in V1; autosave needs undo/redo (Stage 7 B3) first |
| Q4 | Does Properties show **history trend** inline, or only link to the History document? | Properties, History (0b) | Inline sparkline — it is the reason Properties earns its space (§2.3) |
| Q5 | Do Generated documents refresh live when the model changes, or show a **stale banner**? | Generated docs | Stale banner with a Regenerate action — live refresh while reading is disorienting |

---

## Summary

Five panes of furniture, twelve document types, one preview slot, one authoritative navigation
table, eighteen invariants, and one profile in V1. The frame never moves by itself; the centre
always follows the work.
