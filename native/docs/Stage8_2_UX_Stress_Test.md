# Stage 8.2 — UX Stress Test & Implementation Audit

Adversarial review of the frozen Stage 8 / 8.1 UX Contract, conducted as if implementation
started tomorrow. **No redesign. No new philosophy.** The question throughout: *will this
survive five years of feature growth without architectural rework?*

**Verdict: the philosophy holds. The contract has 5 defects that would force rework if left,
and 4 significant omissions.** All are fixable without changing the philosophy.

---

## 1. Strengths (what must not change)

| Strength | Why it survives |
|---|---|
| **Stable Frame / Fluid Documents** | The single highest-value decision. Every future surface classifies cleanly as furniture or document, and the frame never becomes a negotiation |
| **Adapt activation, never geometry** | Testable, falsifiable, and eliminates an entire defect class. A reviewer can check it mechanically |
| **Source as a document** | Correctly identifies bursty-high-value content. Directly enables Coverage Heatmap and Git Diff later with zero frame change |
| **Bottom group defined by *question*, not content** | Output/Problems/Results/Execution Summary cannot drift into each other — the strongest anti-overlap device in the contract |
| **Blank navigation cells are binding** | Turns omission into prohibition. Prevents "helpful" focus steals accumulating |
| **Capability honesty (inv. 18)** | Already prevented three fake features in this project |

---

## 2. Weaknesses — defects that force rework if unaddressed

### D1 — Left and right edges are single panes, not groups **(CRITICAL)**

§2.1 assigns Explorer to the left and Properties to the right as *panes*. The bottom is already
a *group*. The moment a second pane belongs on the right — **AI Assistant is the obvious
five-year certainty** — it must either displace Properties or create a group.

**Creating a tab group where a single pane was is a layout-schema migration that invalidates
every persisted `layout.xml` in the field.** Every user loses their arrangement on upgrade.

**Fix (non-breaking, do it now):** declare **all three edges as tab groups from day one**, each
with one member in V1. Costs nothing today; avoids a forced migration later.

### D2 — The furniture list is closed, but the categorisation test is open **(CRITICAL)**

§2.1 says "Five panes. Nothing else becomes permanent furniture." §1.3 supplies a test that
would **admit** AI Assistant as furniture. The contract contradicts itself, and the contradiction
will be resolved ad-hoc under delivery pressure.

**Fix:** replace the fixed count with an **edge budget**. The scarce resource is edge *space*,
not pane *count*:

> Left ≤ 2 panes · Right ≤ 2 panes · Bottom ≤ 4 tabs.
> A new pane must pass §1.3 **and** name the pane it tabs beside. Exceeding a budget requires
> displacing an existing member, not widening the frame.

### D3 — Document identity forbids split views **(CRITICAL)**

Invariant 11 ("opening an already-open document activates it; duplicates are impossible") makes
`DocumentId` the sole identity. But Q1 anticipates document splitting — and side-by-side
comparison of **the same** file is the primary reason to split.

Under invariant 11, "open this file in the other group" is *impossible by contract*. Adding it
later changes document identity, which changes persistence, which is a breaking change.

**Fix now:** identity becomes `(DocumentId, ViewIndex)` with `ViewIndex = 0` default. V1 only
ever creates view 0, so behaviour is identical — but the schema is already correct.

### D4 — Global selection vs document-internal selection is unreconciled **(HIGH)**

Stage 6 §8 makes `ISelectionContext` the single source of selection. 8.1 never says whether a
document's *internal* selection (a caret in Source, a row in a Results table) writes to it.

If it does, Properties flickers as the caret moves and the "single source" becomes noise. If it
doesn't, that must be stated or two developers will implement it differently — one of them
wrongly.

**Fix:** state explicitly —

> Global selection is the **domain-entity** selection (Project/Environment/Unit/Function/Test)
> and is written **only** by the Explorer, breadcrumb, Quick Open and failure navigation.
> Document-internal selection is **local** and never writes to the global context.

### D5 — Reset Layout scope is ambiguous, and contradicts the implementation **(HIGH)**

8.1 §4 lists Reset Layout with blank Document/New-doc cells — implying documents are untouched.
But the **current implementation replays a serialized factory snapshot**, and an AvalonDock
layout snapshot *includes the document well*. Reset therefore closes or rearranges the user's
open documents today.

Worse: if a document is dirty, Reset destroys unsaved work with no prompt.

**Fix:** Reset Layout is a **furniture-only** operation. Documents, their order, pinned state and
dirty state survive untouched. If the implementation cannot separate them, Reset must prompt.

---

## 3. Omissions — approved in Stage 5, silently dropped in 8.1

### O1 — Quick Open, Command Palette, Breadcrumbs and Navigation History are absent **(CRITICAL)**

Stage 5 §3 established four navigation mechanisms and stated that **search, not the tree, is the
primary path at scale**. The 8.1 navigation contract contains **none of them**. A contract
"precise enough that two developers build the same UX" currently omits the primary navigation
method.

At the Review 7 scale (18,000 functions) tree navigation is not viable as the main path — this
omission is not cosmetic.

**Fix:** add to the navigation contract, all V1:

| Action | Pane | Document | Preview | Notes |
|---|---|---|---|---|
| Quick Open (`Ctrl+T`) → select | — | Target document | **Yes** | Search is browsing |
| Command Palette (`Ctrl+Shift+P`) | — | per command | — | Enumerates the command registry |
| Breadcrumb segment | — | — | — | Sets global selection only |
| Back / Forward (`Alt+←/→`) | — | Restores prior location | Reopens as preview if it was one | §O2 |

### O2 — Navigation history has no owner or semantics **(HIGH)**

Back/forward is referenced nowhere in 8.1. Unowned, each document will grow its own, and
back/forward will behave differently per tab — the classic inconsistency.

**Fix:** history is **global**, owned by the navigation service, recording
`(DocumentId, ViewIndex, position, globalSelection)`. Going Back to a **closed preview reopens it
as a preview** (replacing the current one). Going Back to a closed pinned document reopens it
pinned. Deterministic, and it must be written down.

### O3 — Build/compile failure has no navigation path **(HIGH)**

Invariant 15 says a failure jump opens the Test Editor. That assumes a *runtime test failure*.
When the **harness fails to compile**, there is no test to open — the contract has no answer, and
this is a common everyday case.

**Fix:** a build failure activates **Problems** (not Results), and its entry navigates to the
offending unit's **Source document** at the reported line. Distinct path, explicitly specified.

### O4 — Tab overflow and bulk-close are unspecified **(MEDIUM)**

Review 4's "user double-clicks 100 functions" produces 100 pinned tabs. The contract has no tab
cap (correct — caps are hostile) but also no overflow UI and no *Close Others / Close All /
Close to the Right*. Without them the well becomes unusable and users resort to restarting.

---

## 4. Edge cases found

| # | Scenario | Problem | Required rule |
|---|---|---|---|
| E1 | Edit a **preview** document | If promotion happens *after* the edit is applied, a subsequent preview-open can close a **dirty preview** → silent data loss | **Promotion must precede the edit**, atomically |
| E2 | Preview A → preview B → Back | A is closed; Back must recreate it, which evicts B | Legal; state it (O2) |
| E3 | Floating pane on a monitor later disconnected | Restores off-screen, invisible, unreachable except Reset | Validate **every floating window** against the virtual screen on restore; re-dock or centre failures |
| E4 | Reset Layout with a dirty Test Editor | Current implementation may discard it | D5 |
| E5 | Same function opened from Explorer *and* from a failure | Same `DocumentId` → activate. But the failure wants a **different line** | Position is **not** part of identity; navigation carries position separately |
| E6 | `F8` after a re-run | The failure list changed; "next failure" is ambiguous | `F8` walks the **current** list from the top after each run completes |
| E7 | Two Test Studio instances, one project | Both write `layout.xml`; last writer wins silently | Last-writer-wins is acceptable, but must be **stated**, not discovered |
| E8 | Project closes while a document is dirty | Contract says all project documents close | Must prompt **before** closing the project, not per-document |
| E9 | Splitter dragged to zero width | Pane becomes invisible but "visible" — panel strip won't offer it | Enforce a minimum pane extent (~120px) |

---

## 5. Scalability concerns (400 units · 18k functions · 120k tests)

| Concern | Assessment |
|---|---|
| Explorer tree | **OK** — lazy children + recycling virtualization already proven at 100k in tests |
| Search as primary | **BROKEN by omission** — see O1. At this scale the tree is an orientation aid, not a navigation method |
| Snapshot memory | **Acceptable** — ~120k test records ≈ tens of MB. Worth measuring, not redesigning |
| Overview validation counts | **Risk** — "count Problems by severity" over 120k tests on every open is O(n) per render. Must be computed once per validation pass and cached |
| Results grid | **OK** — virtualized, failures-first filter default |
| Problems pane | **Risk** — an environment misconfiguration can emit one diagnostic *per test*. Needs de-duplication/grouping by code, or the pane becomes 120k rows |
| Document well | **Risk** — see O4 |

---

## 6. Long-term maintainability (5-year feature growth)

| Future feature | Frame survives? | Where it lands |
|---|---|---|
| **AI Assistant** | Only with **D1** fixed | Right edge group, tabbed with Properties |
| **Call Graph** | Yes | Document |
| **Coverage Heatmap** | Yes — *strongest evidence the philosophy is right* | An **overlay** on the Source document gutter; no new surface at all |
| **Git Diff** | Yes | Reuses the Diff document |
| **Requirements Traceability** | Yes | Document + a Test Editor section |
| **Review Comments** | Only with **D1** fixed | Right edge group |
| **Diagnostic Trace Viewer** | Yes | Document |
| **Memory Viewer** | **Strained** | Bottom group would reach 5 tabs — see the edge budget in D2 |

**Conclusion:** the frame survives all eight *provided D1 and D2 are fixed*. Without them, the
second right-edge pane forces a layout migration and the bottom group grows without limit.

---

## 7. Review 10 — Missing concepts, triaged

| Concept | Verdict | Reasoning |
|---|---|---|
| **Global Search / Quick Open** | **V1 — mandatory** | The primary navigation method at scale; its omission is O1 |
| **Command Palette** | **V1** | Approved in Stage 5; the answer to shallow menus |
| **Breadcrumbs** | **V1** | Cheap, and the only always-visible answer to "where am I?" |
| **Navigation History** | **V1** | O2 |
| **Session Restore** (reopen last project) | **V1** | Expected of any project tool; one settings flag |
| **Recently Viewed documents** | Later | MRU of documents; low value until the well is busy |
| **Bookmarks / Favourites** | Later | Genuinely valuable at 18k functions, but not before search exists |
| **Scratch Notes** | **Never** | `TestCase.justification` already exists and is the honest home for rationale |
| **Task List / TODOs** | **Never** | Problems covers actionable state. This is not an IDE |

---

## 8. Review 11 — Every invariant challenged

| # | Invariant | Rating | Action |
|---|---|---|---|
| 1 | Source is always a document | **Strong** | Keep |
| 2 | The five are always furniture | **Needs D1/D2** | Reword to "furniture members are furniture"; the *list* is budgeted, not fixed |
| 3 | Output never a document; Execution Summary never a pane | **Strong** | Keep |
| 4 | No automatic geometry change | **Needs exception** | Add: "…after startup restore completes." Startup restore *is* the app setting geometry |
| 5 | Panel strip always present, never hidden | **Too restrictive** | Soften: visible by default; hiding is user-initiated only. Dogmatic on small screens |
| 6 | Hidden panes restorable in one click | **Strong** | Keep |
| 7 | Selecting does not open | **Needs clarification** | Arrow-key = select; **Enter = open**. State it, or list navigation diverges |
| 8 | One preview at a time | **Needs clarification** | **Per tab group**, not global. Forward-compatible with splitting |
| 9–10 | Preview reuse / edit promotes | **Strong but incomplete** | Add E1: promotion precedes the edit |
| 11 | No duplicate documents | **Dangerous** | See D3 — blocks split views. Add `ViewIndex` |
| 12 | Generated read-only, no save path | **Strong** | Keep |
| 13 | Dispose on close | **Strong** | Keep — it is the W1 leak guard |
| 14 | Run never opens a document or steals focus | **Strong** | Keep |
| 15 | Failure jump opens Test Editor | **Missing exception** | O3 — build failures have no test |
| 16 | Never force-show a pane | **Strong** | Keep |
| 17 | No modal for expected failures | **Strong** | Keep |
| 18 | No capability shown the engine lacks | **Strong** | Keep — highest-value rule in the project |

**Missing invariants** to add:
- **19.** Focus after closing a document moves to the next tab in the same group, or to the document well if none.
- **20.** Every action in the navigation contract is reachable by keyboard.
- **21.** No pane may be sized below its minimum extent (E9).

---

## 9. Recommended clarifications (non-breaking, adopt now)

1. All three edges are **tab groups** (D1)
2. Edge **budgets** replace the fixed furniture count (D2)
3. Identity becomes `(DocumentId, ViewIndex)` (D3)
4. Global vs document-internal **selection** boundary (D4)
5. Reset Layout is **furniture-only** (D5)
6. Add Quick Open, Command Palette, Breadcrumb, Back/Forward to the navigation contract (O1)
7. Navigation history is **global**, with defined reopen semantics (O2)
8. Build-failure navigation path via Problems → Source (O3)
9. Tab overflow + Close Others/All/Right (O4)
10. Preview promotion **precedes** the edit (E1)
11. Floating windows validated against the virtual screen (E3)
12. `F8` walks the current list from the top (E6)
13. Invariants 19–21 added; 4, 5, 7, 8, 11, 15 amended

---

## 10. Postpone until after V1

| Item | Why |
|---|---|
| Document splitting | Design the *identity* now (D3), build the feature later |
| Workspace profiles beyond Default | Already recommended in 8.1 §7; this audit reinforces it — profiles only earn value once splitting exists |
| Bookmarks, Recently Viewed | Need search first |
| Second right-edge pane (AI Assistant) | Reserve the *slot* (D1); build later |
| Diff-beside-test (split) | The single strongest post-V1 UX win — see below |

---

## 11. Review 8 — the one workflow awkwardness worth fixing

Walking the failure loop against the contract, everything holds except one point:

> **Diff and History are documents that occupy the same centre as the Test Editor.**

To compare expected vs actual, the engineer leaves the test they are fixing; to return, they tab
back. **The comparison and the fix cannot be seen together** — precisely when both are needed.
That is a genuine context loss in the product's most important workflow.

Two acceptable resolutions, both post-V1:
- **(a)** Diff opens in a **split beside** the test (needs D3 + splitting), or
- **(b)** Expected-vs-actual renders **inline in the failure banner**, with the full Diff document reserved for run-vs-run comparison.

**(b) is cheaper and probably better**: for a scalar mismatch the whole "diff" is two values, and
a dedicated document is over-machinery. Recommend (b) for V1, (a) later.

---

## 12. Final verdict

> **The UX Contract survives the stress test. The philosophy needs no change.**
>
> Five defects (D1–D5) and four omissions (O1–O4) would each force rework if discovered during
> implementation. **All are fixable now as clarifications, and none alters Stage 8's philosophy.**
>
> Two are structural and must be fixed before any layout persistence ships, because both change
> the persisted schema: **edges as tab groups (D1)** and **`(DocumentId, ViewIndex)` identity
> (D3)**. Deferring either means a forced migration that discards every user's saved layout.
>
> One finding is a live contradiction with existing code: **Reset Layout (D5)** currently replays
> a full AvalonDock snapshot, which rearranges the document well and can discard unsaved work.
> That is a defect in the build today, not a future risk.
>
> The single most serious omission is **O1** — a navigation contract that omits the navigation
> method Stage 5 designated primary at scale.

**Recommendation:** adopt §9 as amendments to Stage 8.1, fix D5 in code, and proceed. The
contract is sound; it was incomplete rather than wrong.
