# Stage 8 — UX Architecture Specification (Frozen)

The workspace contract for CanDoIt Test Studio. Supersedes the workspace-mode portions of
Stage 5 §4 and Stage 5.2 §6. Everything built from here conforms to this document.

**Design only. No code, no controls, no implementation.**

---

## 1. Product philosophy

CanDoIt Test Studio is **not an IDE**. It is a tool for three activities, in the order they
consume an engineer's day:

1. **Understanding failures** — where the hours actually go
2. **Executing tests** — the fast, repeated loop
3. **Authoring tests** — bursty, deliberate

Every UX decision is judged against those three. Notably, *writing code* is not on the list:
source is read for comprehension, never edited here. That single fact removes most of what
makes a general IDE's workspace complicated.

**The primary loop is not "author → run". It is "run → fail → understand → fix → re-run."**
The workspace is optimised for the second.

---

## 2. Workspace philosophy

> ### Stable Frame, Fluid Documents
>
> The frame belongs to the user. The centre belongs to the task.

**The rule, stated precisely:**

> **The application adapts ACTIVATION. It never adapts GEOMETRY.**

| The application MAY | The application MUST NEVER |
|---|---|
| Open a document | Resize a pane |
| Activate a document tab | Move or re-dock a pane |
| Activate a pane tab within its existing group | Show a hidden pane |
| Move keyboard focus | Auto-hide or un-auto-hide a pane |
| Update a badge or status segment | Change the frame in response to selection, execution or content |

**Three clarifications that keep the rule unambiguous** — each of these is user-invoked and
therefore permitted: *Reset Layout*, *workspace presets* (`Ctrl+1..4`), and *View-menu pane
toggles*. The rule prohibits **automatic** geometry change only.

**The hidden-pane edge case.** If a pane that would receive attention is hidden — Results is
closed when a run finishes — the application does **not** force it open. The user hid it
deliberately. Instead the outcome surfaces where it costs nothing: the **status bar**
(`40 tests · 38 ✓ · 2 ✗`) and a **count badge on the panel strip**. Discoverable, never
intrusive.

### Why not adaptive layouts

Rejected deliberately, for three reasons:

1. **Spatial memory is the primary navigation mechanism.** Eight hours a day teaches the hand
   where Output lives. Rearrangement destroys that permanently, because location can never be
   trusted again.
2. **The failure mode is asymmetric.** A correct guess saves one click. A wrong guess costs
   your place, your scroll position and your train of thought mid-investigation.
3. **It fights customisation.** Once a user arranges their workspace, automatic switching must
   either overwrite their work or be suppressed — and now two owners compete for the frame.

---

## 3. Furniture vs Documents

| | **Furniture** (tool panes) | **Documents** |
|---|---|---|
| Position | Fixed, user-owned, persistent | Flow through the centre well |
| Lifetime | Whole session | Opened and closed with the work |
| Cost when unused | Auto-hidden or hidden | **Zero — not open** |
| Answers | "Where am I / what happened?" | "What am I working on?" |

### Furniture — the final list

| Pane | Edge | Why it earns permanent space |
|---|---|---|
| **Project Explorer** | Left | The spine of the domain hierarchy; navigation is constant and structural |
| **Properties** | Right | Selection inspector, read constantly while authoring; right keeps it clear of both navigation and the centre |
| **Results** | Bottom (primary tab) | The outcome surface of the core loop — the first thing looked at after every run |
| **Output** | Bottom (tabbed) | Ambient diagnostics; scanned, not read continuously |
| **Problems** | Bottom (tabbed) | **Added — see below** |

**I am adding Problems, which your list omitted.** This product validates continuously and
emits real diagnostic codes (`CDI-CONFIG-*`, `CDI-TEST-*`, `CDI-STUB-*`). Validation is
*ambient*, not a report you generate on request — it must have a persistent home, exactly as an
error list does in every engineering tool. Your list placed "Validation Report" among the
documents; I think that is the wrong category and would leave authoring errors homeless.

**Source Viewer is removed from the furniture.** Justified in §3.1.

### 3.1 Source Viewer must be a document — the justification

You framed this as "a pane whose visibility should be automated." I think the framing itself is
the error: **Source is content, not furniture.**

Your observation was right — a tester running suites never reads source, and reserving a large
permanent region for it is waste. But your stated reason understates its value. The single most
important moment in this product is when a test fails and an engineer must understand *why*, and
at that moment source, test data and expected-vs-actual are exactly what is needed together.

So source is not low-value. It is **high-value but bursty** — and bursty is precisely the
profile a document serves and a pane serves badly:

- Tester running suites: never opens it, costs **zero**
- Engineer investigating: opens it, closes it, no layout disturbed
- No automation, no guessing, no lost spatial memory

This resolves your original complaint *without* adaptive layouts.

### Documents — deliverable now vs later

| Document | Status |
|---|---|
| Welcome | Now |
| Project Overview | Now (structure only — see §5) |
| Function Source | Now |
| Generated Harness / Stub | Now (read-only; ABI exposes harness text) |
| Test Editor | Blocked — needs the Phase 0a mutation ABI |
| Diff Viewer | Blocked — needs run results |
| Execution Report, Coverage Report, History | **Blocked — no ABI.** Not designed here (§9) |

---

## 4. Default layout (factory)

```
┌──────────────────────────────────────────────────────────────────────┐
│  Title bar · command bar · run bar                                   │
├────────────┬────────────────────────────────────┬────────────────────┤
│            │                                    │                    │
│  Project   │        DOCUMENT WELL               │    Properties      │
│  Explorer  │  Welcome · Overview · Test Editor  │                    │
│            │  Source · Generated · Diff         │                    │
│  300 px    │            (fills)                 │      320 px        │
│            │                                    │                    │
├────────────┴────────────────────────────────────┴────────────────────┤
│  Results │ Output │ Problems                              220 px     │
├──────────────────────────────────────────────────────────────────────┤
│  Status bar                                                          │
└──────────────────────────────────────────────────────────────────────┘
```

**Why each position** — reasoning, not aesthetics:

- **Explorer left.** Reading order starts left; navigation is the entry point to every task, and the domain hierarchy is deep and narrow, which suits a tall, narrow region.
- **Documents centre.** The largest region goes to the thing being worked on. Non-negotiable.
- **Properties right.** Adjacent to the centre (it describes what is selected there) but out of the navigation path. Never becomes an editing surface.
- **Results/Output/Problems bottom.** All three are *scanned*, not read continuously; wide-and-short suits tabular scanning. Bottom keeps them out of the reading path until wanted.
- **Results is the default active tab**, not Output. The core loop is failure investigation, and Results is its entry point.

One trade-off stated openly: tabbing Results with Output means they cannot be seen
simultaneously. I accept this because failure *detail* belongs in the test document (expected
vs actual, stub call counts), not in the raw log — so the common case does not need both.

---

## 5. User workflows

### 5.1 Authoring a test

```
Explorer → select Function → Enter/double-click
   → Test Editor document opens in centre, focus in it
   → Properties shows the function; Problems shows live validation
   → Ctrl+N adds a case · Ctrl+D duplicates (the real pattern for boundary sets)
   → F5 runs
```
**Automatic:** the Test Editor document opens; focus moves into it; validation updates.
**Not automatic:** no pane moves; Source does not open; nothing resizes.

### 5.2 Executing tests

```
F5 (or Run) → run bar shows progress, cancellable
   → on completion: Results tab ACTIVATES within the bottom group
   → status bar shows counts; Problems badge updates
```
**Source is not shown** — it adds nothing to a green run. The focused document stays where it
was, so a pass returns you exactly where you left off. If Results is hidden, the counts appear
in the status bar and the panel-strip badge; the pane is **not** forced open.

### 5.3 Failure investigation — the loop that matters most

```
Results (failures first) → F8 / click a failure
   → the TEST document opens and activates, with a failure banner
     (expected vs actual, stub call counts) and links: [Diff] [Output] [Source]
   → fix the value → F5 → F8 to the next failure
```

**A deliberate refinement of your proposal:** the failure jump opens the **test**, not the
source. The test document is where the failure is *explained*; source is where it is
*understood*, and only sometimes needed. Opening both would guess at intent and consume the
centre. Source is one keystroke away when wanted.

Throughout: **the frame never moves.** Explorer, Properties and the bottom group hold position
across the entire fix loop, so the engineer's attention never has to re-acquire the layout.

---

## 6. Screen transitions

| From → To | What changes |
|---|---|
| Launch (no project) | Welcome document in the centre; panes show empty states |
| Open project | Project Overview document opens and activates; Explorer populates; Welcome may remain as a tab |
| Select node | Properties updates. **Nothing else.** |
| Activate function | Test Editor document opens |
| Go to Source | Source document opens |
| Run | Progress in run bar → Results tab activates |
| Close project | Explorer clears, documents close, Welcome returns |

**In every row, the frame is identical.** Only document tabs and pane activation differ.

---

## 7. What opens automatically

A short list, deliberately:

1. **Welcome** — at launch with no project
2. **Project Overview** — on opening a project
3. **Test Editor** — on activating a function or test (double-click / Enter)
4. **The test document** — on jumping to a failure
5. **Results tab activation** — on run completion, *if already visible*

Nothing else. In particular, **source never opens on selection** — selection fires constantly
while browsing a tree, and auto-opening would thrash the document well. Source opens only when
the user's action *names* it: Go to Source, double-click a function in source context, or the
explicit link from a failure banner.

---

## 8. What never changes automatically

- Pane size, position, dock side, float state, auto-hide state
- Pane visibility (never auto-shown, never auto-hidden, **never auto-restored**)
- The document well's split arrangement
- The user's workspace preset

**On auto-restoring "essential" panes:** rejected. Auto-restoring something a user deliberately
closed is the same error as auto-switching layouts — the application second-guessing an explicit
action. But the underlying worry is legitimate: a closed pane with no visible way back reads as
a broken application (we lived exactly this defect during Phase 2).

**The fix is discoverability, not magic:** a **panel strip** on the window edge listing every
hidden pane as a one-click restorable chip, plus the View menu, plus Reset Layout. Visible,
honest, no guessing. **Yes to your panel-strip question — it is the reason auto-restore is not
needed.**

---

## 9. Things intentionally omitted

| Omitted | Why |
|---|---|
| Automatic workspace switching | §2 — the central rejected idea |
| Separate Start window | §10 — you were right; conceded |
| Coverage Report, Execution Report, History documents | No ABI. Designing them now would be vapour |
| "Project health" score | An invented metric with no definition behind it |
| Recent Sessions, Tips on Welcome | Sessions need the History ABI; tips are noise until there is something worth tipping |
| Source auto-open on selection | §7 |
| Auto-restore of closed panes | §8 |
| MDI child windows, floating-by-default | Single window, docked by default |

---

## 10. Final recommendation

**Freeze "Stable Frame, Fluid Documents" with the rule "adapt activation, never geometry."**

Three positions where I changed or challenged your proposal:

**1. Single window — you were right, I was wrong.** I proposed a separate Start window last
round. Your argument defeats mine: a start window exists in VS and Rider because they are
*project-agnostic* tools where it functions as a picker across arbitrary solutions. CanDoIt is
single-purpose. A second window would mean two lifecycles, two homes for Recent, and a modal
transition into the real application. **One window; the shell never disappears; Welcome is a
document.**

This creates one tension worth naming: with a single window, the no-project state shows some
empty panes. I do **not** propose a smaller no-project frame — that would be an automatic
geometry change and would break the rule at the very first transition. Instead the emptiness is
solved by *content*: a genuinely useful Welcome document and honest empty states. Your original
"mostly empty application" complaint was caused mainly by Source Viewer occupying the centre
with nothing in it and panes rendering framework type names — both now removed.

**2. Problems is furniture, not a document.** Validation is continuous and ambient. A
"Validation Report" you request on demand would leave authoring errors without a home.

**3. Failure jump opens the test, not source.** The test document explains the failure; source
merely helps understand it. Opening both guesses at intent.

**On your remaining question — closing a project returns to the same shell with Welcome**, not
to a start window. Consistent with the single-window decision, and it makes "close one, open
another" a single-step flow.

The net effect is a **leaner** default workspace than today — which was the correct conclusion
of your original instinct. You were right that we were reserving space we had not earned; the
fix was to change what Source Viewer *is*, not to automate when it appears.
