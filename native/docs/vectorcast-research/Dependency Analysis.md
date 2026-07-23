# VectorCAST — Dependency Analysis & Dependency View (Reverse-Engineered)

**Tasks 4 & 5.** How VectorCAST discovers, represents, and presents dependencies. Labels: **FACT** /
**INFERENCE** / **HYPOTHESIS**. Observed behaviour is kept separate from inferred implementation.

---

## 1. How dependency analysis works (Task 4)

**FACT — resolution is Search-List driven.** VectorCAST parses each UUT and resolves every called
function against the **Search List** (the configured source directories + include paths). "If
VectorCAST cannot find the function's definition in any C/C++ source file in the Search List, then it
creates a stub of the function using the function declaration from a header file." [KB0012320;
AN-ACT-1-009]

**INFERENCE — the core rule.** A referenced symbol is classified by *where its definition lives*:
- definition found in a Search-List source file ⇒ that unit is a **candidate real/dependent unit**;
- definition not found, only a prototype in a header ⇒ a **prototype stub** is synthesised.

This means dependency analysis is fundamentally *symbol resolution over a file set*, not guesswork.

**FACT — granularity is both unit and function.** Historically "only subprograms in dependent units
of the UUT were allowed to be stubbed, and all subprograms in stubbed units had to be stubbed." Since
v5.0, **Stub-By-Function (SBF)** allows "functions in the unit [to] be stubbed individually, while
others in the unit are not stubbed." [KB0012320]

**INFERENCE.** So the dependency model carries two levels simultaneously:
- **Translation-unit level** — unit A depends on unit B (B is a file in the Search List);
- **Function level** — function `a()` in A calls `b()` in B; SBF resolves stub/real at this level.
The UI and the `.env` therefore express decisions at *both* granularities.

**Task 4 direct answers:**

| Question | Answer | Label |
|---|---|---|
| Is dependency expansion automatic? | Yes — discovery happens automatically during parse of the UUTs against the Search List. | FACT [KB0012320] |
| Recursive dependencies? | Dependencies of dependencies are reachable by the same symbol-resolution rule; whether they are *expanded and offered for real linkage by default* is a **configuration** decision, not automatic real-linking. | INFERENCE |
| Function-level or TU-level? | **Both.** TU-level by default; function-level via SBF. | FACT |
| Dependency graph cached? | The parse/program database is written to disk (build artifacts incl. `UNITDATA.VCD`) and reused until rebuild; DataAPI reads Units/Functions/Parameters/Globals from it without re-parsing. | INFERENCE [DeepWiki; SN-ACT-1-004] |
| Incremental analysis? | Rebuild re-derives; there is no documented guarantee of fine-grained incremental re-parse. | HYPOTHESIS |
| Cycles represented? | A↔B mutual calls are ordinary edges; resolution is per-symbol so a cycle does not change the real/stub classification. | INFERENCE |

**HYPOTHESIS — recursion default.** VectorCAST most likely does **not** transitively real-link the
entire closure by default: the default posture is "UUT real, its direct dependents stubbed," and
pulling a dependent in as real is a user/config action. This matches the tool's isolation-first
philosophy but is not stated verbatim in the sources reviewed. Unverified.

## 2. Implementation model (inferred, kept separate from behaviour)

**INFERENCE — the analysis produces a program database** containing, per the DataAPI surface: source
files, units, functions and parameters, global variables, and types. [SN-ACT-1-004] The dependency
graph is an edge set over functions (caller→callee) with each callee annotated by *definition
location* (in-Search-List unit vs prototype-only).

**INFERENCE — classification, not closure.** The engine's job at analysis time is *classification*
(real-able vs must-stub) plus *default assignment* (what is stubbed out of the box). Computing an
actual link set is a build-time consequence of the stub configuration, not the analysis itself.

## 3. The Dependency View (Task 5)

**FACT — a tree with per-unit and per-function nodes exists.** The test-case / environment tree shows
UUTs and stubbed subprograms; prototype stubs are grouped: "Prototype-stubs are grouped under the name
*Stubbed Subprograms* instead of under the name of a unit." Functions can be checked/unchecked to
control stubbing, and "to remove functions from the Test Case Tree, you can uncheck an option and
rebuild." [KB0012320; release notes]

Documented / strongly-inferred view characteristics:

| View facet | Behaviour | Label |
|---|---|---|
| **Tree structure** | Units at top level; functions/subprograms beneath; a synthetic **"Stubbed Subprograms"** group for prototype stubs. | FACT (grouping) / INFERENCE (exact nesting) |
| **Node types** | Unit (UUT), Unit (stubbed dependent), Function/Subprogram, Prototype-stub, Global. | FACT (these categories exist) / INFERENCE (as distinct node kinds) |
| **Checkbox state** | Checkbox next to a name toggles stub vs real (SBF). "selecting the checkbox next to its name." | FACT [KB0012320] |
| **Expand / collapse** | Standard tree expand/collapse over units→functions. | INFERENCE |
| **Icons** | Distinct icons/decorations for UUT vs stub vs prototype-stub vs global. | HYPOTHESIS (typical of the GUI; not cited) |
| **Filtering / grouping / search** | Grouping by unit is documented (the "Stubbed Subprograms" group); filter/search over large trees. | INFERENCE (grouping FACT; search HYPOTHESIS) |
| **Reason-for-dependency** | The tree conveys *that* a symbol is stubbed and its grouping; an explicit "why is this here" edge explanation is not documented. | HYPOTHESIS (likely absent as first-class) |
| **Navigation** | Selecting a function navigates to its test cases / source. | INFERENCE |

**Screenshots.** None are reproduced here (documentation is largely gated PDFs/KB). The
*VectorCAST/Cover User's Guide* and the *Enterprise Testing User Guide* (linked below) contain the
canonical tree/coverage screenshots.

**HYPOTHESIS — "reason for dependency" is a gap.** VectorCAST's view answers *what* is stubbed and
*at what granularity*, but does not appear to surface, per node, *which call edge pulled it in*. This
is called out again in the optional-enhancements section of *Recommended Architecture.md* (Task 14),
because it is exactly the explainability CanDoIt's fact-derived closure can provide.

## 4. Observed vs inferred — summary

- **Observed (FACT):** Search-List-driven resolution; prototype stubs from headers; TU-level default
  stubbing + function-level SBF; checkbox toggling + rebuild; "Stubbed Subprograms" grouping; a parse
  database exposed via DataAPI.
- **Inferred:** two-level (TU + function) edge model; classification-then-configuration ordering; DB
  caching until rebuild; cycles as ordinary edges.
- **Hypothesis:** no default transitive real-linking; no per-node "reason for dependency"; icon set
  and search facets.

---

## Sources

- Stub Functions Without a Prototype (KB0012320) — https://support.vector.com/kb?id=kb_article_view&sysparm_article=KB0012320
- Configuring Source and Include Paths (AN-ACT-1-009) — https://cdn.vector.com/cms/content/know-how/_application-notes/AN-ACT-1-009-VectorCAST_Configuring_Source_and_Include_Paths.pdf
- Enterprise Data API (SN-ACT-1-004) — https://support.vector.com/sys_attachment.do?sys_id=0db963ec1b7dda14afd085d2604bcb4a
- Python Bridge Architecture (DeepWiki) — https://deepwiki.com/vectorgrp/vector-vscode-vcast/8.6-python-bridge-architecture
- VectorCAST/Cover User's Guide — https://manualzz.com/doc/html/28532580/vectorcast-cover-code-coverage-user-s-guide
- Enterprise Testing (Manage) User Guide — https://cdn.vector.com/cms/content/products/VectorCAST/Docs/User_Guides/vcast_enterprise.pdf
