# VectorCAST — Environment Architecture (Reverse-Engineered)

**Task 1.** Reverse-engineered independently of CanDoIt, from published behaviour and documentation.
Every statement is labelled **FACT** (documented or directly observable, with citation),
**INFERENCE** (logically derived from facts, not explicitly stated), or **HYPOTHESIS** (plausible,
unverified). No mapping to CanDoIt appears here — see *CanDoIt Compatibility Report.md* (Task 11).

Product note: "VectorCAST" here means VectorCAST/C and /C++ (the tool also supports Ada). The unit
tester is *VectorCAST/C++*; coverage is *VectorCAST/Cover*; multi-environment management is
*VectorCAST/Manage* (a.k.a. "Enterprise Testing" / "VectorCAST/QA").

---

## 1. The two-level model: Project and Environment

**FACT.** There are two distinct persisted units:

- A **Manage Project** — a `.vcm` file plus a project directory. "The `.vcm` file is an XML file that
  contains items analogous to those found in the Project Tree… maintained and updated by VectorCAST
  and should normally not be edited. It must be kept under Configuration Management." VectorCAST
  "creates a directory with the project name… It contains all the files and directories that comprise
  a VectorCAST Project." [Manage/Enterprise User Guide; SCM KB0013870]
- An **Environment** — the actual unit-test harness for a set of source files, represented by a `.vce`
  file and an environment directory. A workspace is scanned "for all `.vce` files" and each yields
  "test and coverage data." [DeepWiki: vector-vscode-vcast Python Bridge]

**FACT.** "The environment directory contains sub-directories for each test environment." A Manage
project therefore *contains* environments. [Manage User Guide]

**INFERENCE.** The Project is an orchestration layer (which compilers, which test-suites, which
environments, build/execute status across all of them). The Environment is the atomic unit of
testing: one harness, one built executable, one coverage database. A Project is optional scaffolding;
an Environment can exist and be built stand-alone via `clicast` without a Project.

## 2. Major concepts and responsibilities

| Concept | Responsibility | Evidence |
|---|---|---|
| **Manage Project (`.vcm`)** | Groups environments; holds Compiler nodes, Testsuite nodes, configurations; tracks per-environment build/execute status. | FACT — `.vcm` XML mirrors the Project Tree [Manage UG] |
| **Compiler node / configuration** | A named compiler+target setup, from a "Compiler template"; environments are built under it. | FACT — "Compilers created based on a selected Compiler template" [Manage UG] |
| **Testsuite node** | A named grouping of environments/test executions under a compiler. | FACT — "Testsuites added under your Manage project" [Manage UG] |
| **Environment (`.vce` + dir)** | One test harness over a chosen set of units; owns test cases, coverage, results. | FACT [DeepWiki; Enterprise UG] |
| **Unit Under Test (UUT)** | A compilation unit to be tested. "In C or C++, a UUT is a single source file." | FACT [search: UUT definition] |
| **Stubbed / dependent unit** | A unit the UUT depends on whose functions are replaced by stubs rather than compiled real. | FACT — "stubs of dependent units" [KB0012320] |
| **Dependency set / Search List** | The resolved set of source files and include paths VectorCAST parses to find definitions vs. prototypes. | FACT [AN-ACT-1-009] |
| **Stub configuration** | Per-unit / per-function decision: real vs stub, and which stub mechanism. | FACT — SBF, prototype stubs [KB0012320] |
| **Compiler configuration (`CCAST_.CFG`)** | Compiler command, flags, target word sizes, dialect switches (e.g. `VCAST_HAS_LONGLONG`). | FACT [clicast KB; release notes] |
| **Test harness** | Generated C/C++ driver + stub code + instrumentation that wraps the UUT into an executable. | FACT — "generates (or regenerates) the test harness" [Environment Builder] |
| **Build** | Compile+link of the harness into an executable, using the compiler configuration. | FACT — `clicast … environment build` [clicast KB0012214] |
| **Execution** | Running the built harness against stored test cases, producing actual vs expected results. | FACT [DataAPI] |
| **Coverage (VectorCAST/Cover)** | Source instrumentation + a coverage database recording executed statements/branches/pairs. | FACT [Cover UG] |
| **Test cases** | Persisted input/expected data per function, scriptable as `.tst`. | FACT [DataAPI; Creating Variables KB0012328] |
| **DataAPI** | Read/query interface over the environment database (Units, Functions, Parameters, Globals, TestCases). | FACT [SN-ACT-1-004; DeepWiki] |

## 3. Relationships (entity view)

```
Manage Project (.vcm)
 ├── Compiler (template-based) ──┐
 │     └── Testsuite             │  a Project may hold many of each
 │            └── Environment ◄──┘
 │                   │
 └───────────────────┘
Environment (.vce + <env>/ dir)
 ├── Compiler configuration (CCAST_.CFG)          — how to build
 ├── Search List (source dirs + include paths)     — where to find code
 ├── Unit set
 │     ├── Unit Under Test (real, instrumented)     — 1..*
 │     └── Dependent unit (stubbed)                 — 0..*
 ├── Stub configuration (per unit / per function)
 ├── Coverage configuration (type: Statement / Branch / MC/DC / …)
 ├── Generated harness (driver + stubs + instrumentation)   — regenerated
 ├── Built executable                                        — regenerated
 ├── Test cases (input / expected)                           — persisted
 └── Results + Coverage database                             — regenerated on run
```

**INFERENCE.** The Environment is the join point of four independent axes — *what* is tested (unit
set), *how it is isolated* (stub config), *how it is built* (compiler config), and *what is measured*
(coverage config). Each axis is separately editable and each triggers a regenerate/rebuild when
changed (see *Environment Configuration.md*).

## 4. What is authored vs generated (responsibility split)

**FACT.** The environment's *definition* is captured in a human-readable **environment script** (the
`.env` file) built from `ENVIRO.*` directives (e.g. `ENVIRO.NEW`, `ENVIRO.NAME`, `ENVIRO.STUB`,
`ENVIRO.SEARCH_LIST`, `ENVIRO.DONT_STUB`, `ENVIRO.END`). Building an environment consumes this script.
[release notes: `ENVIRO.DONT_STUB`; AN-ACT-1-009]

**FACT.** The **compiler configuration** is stored separately in `CCAST_.CFG` (Ada: `ADACAST_.CFG`).
[clicast KB; release notes: `VCAST_HAS_LONGLONG`]

**FACT.** The **harness sources, the built executable, and the databases** are generated by the build
and are recreated by *rebuild/regenerate*. Build status is detected by the presence of `UNITDATA.VCD`
in the build directory. [Manage UG; DeepWiki]

**INFERENCE.** Therefore the *authoritative, persistent* description of an environment is small and
declarative (`.env` + `CCAST_.CFG` + test cases `.tst`); everything else is derived and reproducible.
This is the architectural spine of VectorCAST: **a declarative environment definition, plus a
deterministic generator that turns it into a buildable, executable, measurable harness.** (Elaborated
in *Environment Persistence.md*.)

## 5. Control surfaces (how the architecture is driven)

**FACT.** Three interchangeable surfaces drive the same core:

1. **GUI** — the Environment Builder wizard and the Manage project tree.
2. **`clicast`** — the command-line driver, e.g. `clicast -lc environment build <env>`; returns
   documented error codes (`clicast Help ERRor_codes`). [KB0012214]
3. **DataAPI via `vpython`** — a scripting/query interface exposing Units, Functions, Parameters,
   Globals, TestCases, SourceFiles over the environment database. [SN-ACT-1-004; DeepWiki]

**INFERENCE.** GUI, CLI and API are thin front-ends over one engine; the `.env`/`CCAST_.CFG`/`.tst`
scripts are the lingua franca between them. This is why environments are portable and reproducible
from text under SCM.

---

## Sources

- VectorCAST Enterprise Testing (Manage) User Guide — https://cdn.vector.com/cms/content/products/VectorCAST/Docs/User_Guides/vcast_enterprise.pdf
- VectorCAST and Source Code Management (KB0013870) — https://support.vector.com/kb/?id=kb_article_view&sysparm_article=KB0013870
- Stub Functions Without a Prototype (KB0012320) — https://support.vector.com/kb?id=kb_article_view&sysparm_article=KB0012320
- Configuring Source and Include Paths (AN-ACT-1-009) — https://cdn.vector.com/cms/content/know-how/_application-notes/AN-ACT-1-009-VectorCAST_Configuring_Source_and_Include_Paths.pdf
- Enterprise Data API (SN-ACT-1-004) — https://support.vector.com/sys_attachment.do?sys_id=0db963ec1b7dda14afd085d2604bcb4a
- Python Bridge Architecture, vector-vscode-vcast (DeepWiki) — https://deepwiki.com/vectorgrp/vector-vscode-vcast/8.6-python-bridge-architecture
- Clicast Return Statuses (KB0012214) — https://support.vector.com/kb?id=kb_article_view&sysparm_article=KB0012214
- VectorCAST/Cover User's Guide — https://manualzz.com/doc/html/28532580/vectorcast-cover-code-coverage-user-s-guide
- VectorCAST release notes (ENVIRO.DONT_STUB, VCAST_HAS_LONGLONG, coverage rebuild) — https://cdn.vector.com/cms/content/products/VectorCAST/Docs/release-notes/
