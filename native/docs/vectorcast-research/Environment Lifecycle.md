# VectorCAST — Environment Lifecycle & User Interaction (Reverse-Engineered)

**Tasks 2 & 9.** The full workflow, the artifacts at each step, and every user decision (mandatory /
optional / automatic). Labels: **FACT** / **INFERENCE** / **HYPOTHESIS**.

---

## 1. The workflow (Task 2)

```
(optional) Create Manage Project ── choose Compiler template(s), Testsuite(s)
        │
        ▼
Create Environment ─────────────── name it, pick compiler config
        │
        ▼
Configure Search List ──────────── source dirs + include paths + defines
        │
        ▼
Select Units Under Test ────────── which source files are the UUTs
        │
        ▼
Dependency Analysis (AUTOMATIC) ── parse UUTs, discover called units/functions
        │
        ▼
Configure Stubbing ─────────────── per unit/function: real vs stub; stub mechanism
        │
        ▼
Configure Coverage (optional) ──── Statement / Branch / MC/DC / …
        │
        ▼
Build Environment ──────────────── GENERATE harness ─► COMPILE ─► LINK executable
        │
        ▼
Author Test Cases ──────────────── inputs + expected values (GUI, .tst import, or ATG)
        │
        ▼
Execute ────────────────────────── run harness ─► actual vs expected ─► coverage
        │
        ▼
Save (implicit/continuous) ─────── .env / CCAST_.CFG / .tst under the env dir
        │
        ▼
Reopen ─────────────────────────── load .vce / .vcm
        │
        ▼
Modify (units, stubs, compiler, coverage, tests)
        │
        ▼
Regenerate / Rebuild ───────────── new settings applied to a fresh harness
        │
        ▼
Re-execute
```

**FACT — build is the generate+compile step.** The Environment Builder "generates a framework
(environment)… and generates (or regenerates) the test harness itself"; `clicast -lc environment
build <env file>` performs it. [Environment Builder; KB0012214]

**FACT — rebuild re-applies settings.** "If you change a build setting and rebuild an existing
environment, the new build settings will be used to update that environment. For example, if you
change the coverage kind to Statement+Branch that coverage kind will be active after the re-build."
[release notes]

**FACT — dependency analysis is automatic on the Search List.** "If VectorCAST cannot find the
function's definition in any C/C++ source file in the Search List, then it creates a stub of the
function using the function declaration from a header file." Discovery of what to (potentially) stub
is a byproduct of parsing the UUTs against the Search List. [KB0012320]

## 2. Artifact taxonomy (Task 2)

| Step | User action | Generated artifacts | Persistent? |
|---|---|---|---|
| Create project | name, compiler template | `.vcm`, project dir | **Persistent** (FACT) |
| Create environment | name, compiler config | `.vce`, env dir, `.env` skeleton | **Persistent** (FACT) |
| Search List | add dirs/includes/defines | `ENVIRO.SEARCH_LIST` entries in `.env`, `CCAST_.CFG` flags | **Persistent** (FACT/INFERENCE) |
| Select UUTs | check source files | `ENVIRO.UUT` / unit entries in `.env` | **Persistent** (FACT/INFERENCE) |
| Dependency analysis | (none — automatic) | in-memory dependency set; parse database | **Derived** (INFERENCE) |
| Configure stubs | check/uncheck units & functions | `ENVIRO.STUB`, `ENVIRO.DONT_STUB` in `.env` | **Persistent** (FACT) |
| Configure coverage | pick coverage kind | coverage setting in env / `CCAST_.CFG` | **Persistent** (FACT) |
| Build | "Build" / `clicast … build` | harness sources, executable, `UNITDATA.VCD`, parse DB | **Regenerated** (FACT) |
| Author tests | enter/import test data | test case records; exportable `.tst` | **Persistent** (FACT) |
| Execute | "Execute" | results, `cover.db`/coverage data | **Regenerated** (INFERENCE) |
| Reports | generate report | HTML/text/PDF reports | **Temporary/derived** (INFERENCE) |

**INFERENCE — the persistence boundary.** Persistent = the declarative definition (`.env`,
`CCAST_.CFG`) + human-authored test data (`.tst`). Regenerated = harness sources, executable,
databases, coverage, reports. Temporary = build intermediates (object files, logs). This is the same
split identified in *VectorCAST Architecture.md* §4 and detailed in *Environment Persistence.md*.

## 3. User-decision matrix (Task 9)

| Decision | Type | Notes / evidence |
|---|---|---|
| Create a Manage Project | **Optional** | Environments build stand-alone via `clicast`. (INFERENCE) |
| Choose compiler / target | **Mandatory** | No build without a compiler configuration. (FACT — `CCAST_.CFG` required) |
| Set Search List / includes | **Mandatory** (in practice) | Definitions and prototypes are resolved from it; wrong list ⇒ wrong real/stub split. (FACT — AN-ACT-1-009) |
| Select Units Under Test | **Mandatory** | An environment with no UUT tests nothing. (INFERENCE) |
| Dependency analysis | **Automatic** | Runs on parse; not a user step. (FACT — KB0012320) |
| Stub mode / per-unit stub state | **Optional (defaulted)** | VectorCAST proposes a default (dependents stubbed); user may override, incl. SBF. (FACT — SBF, KB0012320) |
| Per-function stub (SBF) | **Optional** | "functions in the unit can be stubbed individually." (FACT) |
| Coverage kind | **Optional (defaulted, often none)** | Selectable; changing it requires rebuild. (FACT — release notes) |
| Build | **Mandatory** | Nothing runs unbuilt. (FACT) |
| Author test cases | **Mandatory to get results** | May be manual, imported `.tst`, or auto-generated (ATG/basis-path). (FACT — DataAPI/ATG) |
| Execute | **Mandatory to get results** | (FACT) |
| Save | **Automatic/implicit** | Definition lives in scripts continuously updated by the tool. (INFERENCE) |
| Regenerate after a change | **Conditional-mandatory** | Required whenever a build-affecting setting changes. (FACT — rebuild applies new settings) |

**HYPOTHESIS.** VectorCAST likely tracks a "dirty" flag (settings changed since last build) to warn
that a rebuild is needed; `UNITDATA.VCD` presence gives *built/not-built*, but staleness relative to
changed settings would need a finer signal. Unverified.

## 4. Reopen / modify / regenerate semantics

**FACT.** Reopening loads from the persisted `.vce`/`.vcm`; the parse database and results already on
disk are reused until a rebuild. [DeepWiki: env scanned for data without rebuilding]

**INFERENCE.** Because the definition is declarative and separate from the generated harness, "modify
→ regenerate" is deterministic: the same `.env`+`CCAST_.CFG` yield the same harness. Test cases
(`.tst`) survive a rebuild because they are keyed to functions/parameters, not to harness line numbers.

**FACT.** Test cases persist across rebuilds and older environments can be migrated (e.g. set
`VCAST_HAS_LONGLONG: TRUE` in `CCAST_.CFG` and rebuild). [release notes] — i.e. the definition is
forward-portable and the harness is disposable.

---

## Sources

- Stub Functions Without a Prototype (KB0012320) — https://support.vector.com/kb?id=kb_article_view&sysparm_article=KB0012320
- Clicast Return Statuses (KB0012214) — https://support.vector.com/kb?id=kb_article_view&sysparm_article=KB0012214
- Configuring Source and Include Paths (AN-ACT-1-009) — https://cdn.vector.com/cms/content/know-how/_application-notes/AN-ACT-1-009-VectorCAST_Configuring_Source_and_Include_Paths.pdf
- Enterprise Testing (Manage) User Guide — https://cdn.vector.com/cms/content/products/VectorCAST/Docs/User_Guides/vcast_enterprise.pdf
- Creating Variables within Test Cases (KB0012328) — https://support.vector.com/kb?id=kb_article_view&sysparm_article=KB0012328
- Python Bridge Architecture (DeepWiki) — https://deepwiki.com/vectorgrp/vector-vscode-vcast/8.6-python-bridge-architecture
- VectorCAST release notes — https://cdn.vector.com/cms/content/products/VectorCAST/Docs/release-notes/
