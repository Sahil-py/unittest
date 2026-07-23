# VectorCAST — Environment Persistence & Data Model (Reverse-Engineered)

**Tasks 3 & 10.** Exactly what an environment stores; what is persisted vs regenerated vs derived; and
the internal data model VectorCAST would need. Labels: **FACT** / **INFERENCE** / **HYPOTHESIS**.
Inferred *without reference to CanDoIt* (Task 10 constraint).

---

## 1. What an environment stores (Task 3)

**FACT — the persisted, human-readable spine:**
- **Environment script (`.env`)** — `ENVIRO.*` directives: name, UUTs, stub/don't-stub decisions,
  search list, coverage/type options. [release notes: `ENVIRO.DONT_STUB`; AN-ACT-1-009]
- **Compiler configuration (`CCAST_.CFG`** / Ada `ADACAST_.CFG`) — compiler command, flags, target
  word sizes, dialect switches (`VCAST_HAS_LONGLONG`). [clicast KB; release notes]
- **Test cases (`.tst`)** — inputs and expected values per function, exportable/importable. [DataAPI;
  KB0012328]
- **User code / custom stubs** — hand-written stub or setup code. [Stub Management.md]
- **Project (`.vcm`)** — for multi-environment projects, the XML tree of compilers, testsuites,
  environments, and status. [Manage UG]

**FACT — the regenerated build products:**
- Generated **harness sources** (driver + stubs + instrumentation).
- The **built executable**.
- The **parse/program database** and **`UNITDATA.VCD`** (build-status marker). [DeepWiki; Manage UG]
- **Coverage data** and **results** produced by execution. [Cover UG]

**Task 3 classification:**

| Item | Persisted | Regenerated | Derived-automatically |
|---|:--:|:--:|:--:|
| Compiler / target / flags (`CCAST_.CFG`) | ✅ | | |
| Include paths / defines / Search List (`ENVIRO.SEARCH_LIST`) | ✅ | | |
| Source-file set / UUT selection (`ENVIRO.UUT`) | ✅ | | |
| Stub / don't-stub / SBF decisions (`ENVIRO.STUB`,`DONT_STUB`) | ✅ | | |
| Coverage kind | ✅ | | |
| Execution / runtime options | ✅ | | |
| Test cases + stub expectations (`.tst`) | ✅ | | |
| User / custom stub code | ✅ | | |
| **Dependency graph / real-vs-stub classification** | | | ✅ (from Search List + parse) |
| Prototype-stub bodies | | ✅ | |
| Generated harness sources | | ✅ | |
| Built executable | | ✅ | |
| Parse database / `UNITDATA.VCD` | | ✅ | |
| Coverage data / results | | ✅ | |
| Reports (HTML/PDF/text) | | ✅ (on demand) | |

**INFERENCE — the persistence principle.** *Persisted = declarative intent + human-authored data.*
*Regenerated = anything a deterministic build can reproduce.* *Derived = classification facts the
parser computes from the intent.* The dependency graph is **not** persisted as a source of truth — it
is recomputed at each build from the Search List; this is why editing the Search List and rebuilding
can change which symbols are real vs stubbed with no other user action. [KB0012320; release notes]

**FACT — build status is a derived signal, not stored intent.** "Build Status Detection checks for
`UNITDATA.VCD` file in build directory to determine if environment is built." [Manage UG] So
"is-built" is read off the filesystem, not recorded in the definition.

## 2. Environment schema — all persistent concepts

```
Environment
  identity:      name, path (.vce), owning project (optional)
  compiler:      → CompilerConfiguration (CCAST_.CFG)
  searchList:    [ sourceDir | includeDir | define ]        (ENVIRO.SEARCH_LIST)
  units:         [ Unit { role: UUT | Stubbed | DontStub, sbf?: bool } ]
  stubDecisions: [ per-unit stub | per-function SBF | UUT-internal stub ]
  coverage:      CoverageConfiguration { kind, exclusions }
  execution:     ExecutionOptions { host|target, timeout, … }
  userCode:      [ custom stub / setup blocks ]
  testCases:     [ TestCase … ]                              (.tst)
```

## 3. Internal data model (Task 10) — inferred entity model

Derived from the DataAPI surface ("source files, data types, functions and parameters, global
variables… input and expected values, pass/fail" [SN-ACT-1-004]) and the persisted artefacts.

**Entities & relationships:**

```
Project (1) ──< (N) CompilerConfiguration
CompilerConfiguration (1) ──< (N) Testsuite
Testsuite (1) ──< (N) Environment
Project (1) ──────────────────< (N) Environment            (also directly navigable)

Environment (1) ──1── CompilerConfiguration (effective)
Environment (1) ──< (N) SourceFile
SourceFile (1) ──< (N) TranslationUnit(Unit)               (C/C++: 1 file ≈ 1 unit)
Unit (1) ──< (N) Function
Function (1) ──< (N) Parameter
Environment (1) ──< (N) GlobalVariable
Function (caller) ──< (N) DependencyEdge >── Function (callee)   [derived, not persisted]
Unit.role ∈ { UUT, StubbedDependent, DontStub }
Function.stubState ∈ { Real, Stubbed(prototype|generated|user) }
Environment (1) ──< (N) TestCase
TestCase (1) ──1── Function (under test)
TestCase (1) ──< (N) InputValue / ExpectedValue / StubExpectation
Environment (1) ──1── CoverageProfile
Environment (1) ──1── ExecutionProfile
ExecutionRun (1) ──< (N) Result >── TestCase
ExecutionRun (1) ──1── CoverageData
```

**Entity responsibilities (INFERENCE unless cited):**

| Entity | Holds | Persisted? |
|---|---|---|
| **Project** | compilers, testsuites, environments, status | ✅ (`.vcm`) FACT |
| **CompilerConfiguration** | toolchain, flags, target type model | ✅ (`CCAST_.CFG`) FACT |
| **Environment** | the whole definition below | ✅ (`.env`) FACT |
| **SourceFile / Unit** | parsed source, unit role | file ✅ / role ✅; parse DB regenerated | FACT/INFERENCE |
| **Function / Parameter / GlobalVariable** | signatures, types | derived (parse DB) — DataAPI-visible | FACT [SN-ACT-1-004] |
| **DependencyEdge** | caller→callee, callee definition-locus | **derived, not persisted** | INFERENCE |
| **StubDecision** | per unit/function stub state | ✅ (`.env`) FACT |
| **TestCase** | inputs, expected, stub expectations | ✅ (`.tst`) FACT |
| **CoverageProfile** | kind + exclusions | ✅ FACT |
| **ExecutionProfile** | host/target, timeouts | ✅ INFERENCE |
| **Result / CoverageData** | actual vs expected, executed items | regenerated FACT |

**Persistence diagram (what touches disk as source-of-truth):**

```
   SOURCE OF TRUTH (SCM)            DERIVED (rebuildable)             VOLATILE
   ┌───────────────────┐           ┌──────────────────────┐         ┌───────────────┐
   │ .vcm (project)    │           │ parse DB / UNITDATA   │         │ object files  │
   │ .env (definition) │  ──build──►│ harness sources       │  ──run──►│ build/run logs│
   │ CCAST_.CFG        │           │ executable            │         │ temp reports  │
   │ .tst (tests)      │           │ coverage data/results │         └───────────────┘
   │ user code         │           └──────────────────────┘
   └───────────────────┘
```

**HYPOTHESIS — database format.** The parse/results/coverage stores are internal binary/SQLite-like
databases (`master.db`/`cover.db`-style names appear in community tooling); exact schema is
proprietary and not needed for a compatible implementation because the DataAPI + scripts are the
stable contract. Unverified.

## 4. Why this split matters (INFERENCE)

- **Reproducibility:** the same four text inputs regenerate an identical harness → environments are
  diffable and SCM-friendly (Vector explicitly requires `.vcm` under SCM). [KB0013870]
- **Forward-portability:** old environments migrate by editing `CCAST_.CFG` and rebuilding; test cases
  survive because they bind to functions, not harness lines. [release notes: `VCAST_HAS_LONGLONG`]
- **Small durable surface:** the persistent definition is tiny relative to the generated harness — the
  design deliberately keeps *intent* separate from *product*.

---

## Sources

- Enterprise Testing (Manage) User Guide — https://cdn.vector.com/cms/content/products/VectorCAST/Docs/User_Guides/vcast_enterprise.pdf
- VectorCAST and Source Code Management (KB0013870) — https://support.vector.com/kb/?id=kb_article_view&sysparm_article=KB0013870
- Enterprise Data API (SN-ACT-1-004) — https://support.vector.com/sys_attachment.do?sys_id=0db963ec1b7dda14afd085d2604bcb4a
- Python Bridge Architecture (DeepWiki) — https://deepwiki.com/vectorgrp/vector-vscode-vcast/8.6-python-bridge-architecture
- Stub Functions Without a Prototype (KB0012320) — https://support.vector.com/kb?id=kb_article_view&sysparm_article=KB0012320
- VectorCAST/Cover User's Guide — https://manualzz.com/doc/html/28532580/vectorcast-cover-code-coverage-user-s-guide
- VectorCAST release notes — https://cdn.vector.com/cms/content/products/VectorCAST/Docs/release-notes/
