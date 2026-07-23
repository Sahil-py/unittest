# CAN Do It — Backend Architecture: System Overview

> Commercial embedded-C unit testing platform (class of VectorCAST / Parasoft C/C++ / Tessy).
> This document set is **architecture only** — no implementation, no parser code.
> The **Compiler Knowledge Base** (`CompilerProfiles/Tasking/…`) is the **source of truth** for all compiler-specific behavior and is *consumed*, never re-derived, by the backend.

---

## 1. Design goals

| Goal | How the architecture achieves it |
|---|---|
| **Compiler-agnostic core** | All compiler knowledge lives in **Compiler Profiles** (data) + **Toolchain Adapter plugins** (behavior). No core module contains a compiler name. |
| **AI-optional** | AI is a side-car *advisor* that only **reads** finished artifacts. Every feature works fully offline with AI disabled. |
| **Everything replaceable** | Modules depend on **abstractions** (interfaces), wired by **Dependency Injection**. Compilers, coverage engines, exporters, AI, and target launchers are **plugins**. |
| **Deterministic build/test path** | The pipeline from source → executable → coverage → report is 100% deterministic and reproducible. AI cannot enter this path. |
| **Data-driven** | Behavior is driven by the Compiler Profile JSON, the Project Database, and configuration — not hard-coded branches. |
| **Separation of concerns** | Each stage owns one responsibility and one slice of data (see §4 Data Ownership). |

---

## 2. Layered view

```
┌──────────────────────────────────────────────────────────────────────────┐
│  CLIENTS (out of scope here): CLI, Web/Desktop UI, CI runners             │
└───────────────▲──────────────────────────────────────────────────────────┘
                │  Application API (façade)  — the only public entry point
┌───────────────┴──────────────────────────────────────────────────────────┐
│  L4  ORCHESTRATION      Workflow/Pipeline Engine · Job Scheduler          │
├───────────────────────────────────────────────────────────────────────────┤
│  L3  DOMAIN SERVICES    Project Import · Interface Analysis ·             │
│                         Stub/Driver/Skeleton Generation · Test Execution ·│
│                         Coverage · Report Engine                          │
├───────────────────────────────────────────────────────────────────────────┤
│  L2  LANGUAGE FRONTEND  Preprocessor · Lexer · Parser · AST ·            │
│                         Semantic/Symbol Resolver                          │
├───────────────────────────────────────────────────────────────────────────┤
│  L1  PLATFORM SERVICES  Compiler Profile Provider · Project Database ·    │
│                         Toolchain/Build Orchestrator · Plugin Host ·      │
│                         Artifact/Workspace Store · Config · Logging       │
├───────────────────────────────────────────────────────────────────────────┤
│  L0  CONTRACTS (Kernel) Interfaces, DTOs, AST contracts, Profile schema,  │
│                         Result/Error types, Event bus contracts           │
└───────────────────────────────────────────────────────────────────────────┘
        ▲                                              ▲
        │ implements                                   │ reads-only (optional)
┌───────┴────────────────────────┐        ┌────────────┴───────────────────┐
│  PLUGINS (replaceable)         │        │  AI SUBSYSTEM (optional)        │
│  Compiler · Coverage · Export ·│        │  AI Advisor + Providers         │
│  Target Launcher · MISRA ·     │        │  (test-vector suggestions,      │
│  AUTOSAR (future)              │        │   explanations, triage)         │
└────────────────────────────────┘        └─────────────────────────────────┘
```

**Golden rule of dependency direction:** everything points *inward/downward* toward **L0 Contracts**. L0 depends on nothing. Plugins and AI depend on contracts, never the reverse.

---

## 3. Module catalog (what modules exist + responsibility + owned data)

| # | Module | Layer | Responsibility (single) | Owns (authoritative data) | Compiler-specific? | Uses AST? | Uses Profile? | Uses AI? | Deterministic? |
|---|---|---|---|---|---|---|---|---|---|
| M0 | **Contracts/Kernel** | L0 | Define all interfaces, DTOs, AST contracts, Profile schema, error/result types, events | Type contracts (no runtime data) | No | Defines | Defines | No | n/a |
| M1 | **Project Scanner** | L3 | Discover files, build inputs, guess project shape from filesystem/build files | Raw file inventory, build-file facts | No | No | No | No | Yes |
| M2 | **Compiler Detector** | L1 | Identify which compiler/version/target a project uses; select a Profile id | Detection evidence → ProfileRef | No* (uses evidence rules) | No | Reads (to match) | No | Yes |
| M3 | **Compiler Profile Provider** | L1 | Load, validate, cache, and serve Compiler Profiles as immutable data | The in-memory Profile registry | No (data host) | No | **Owns access** | No | Yes |
| M4 | **Preprocessor** | L2 | Macro expansion, includes, conditional compilation | Preprocessed translation units, macro trace | No (config from Profile) | No | Reads | No | Yes |
| M5 | **Lexer** | L2 | Bytes → token stream (profile-configured keyword/extension table) | Token streams | No | No | Reads | No | Yes |
| M6 | **Parser** | L2 | Tokens → AST. **Knows only tokens, AST, Profile.** | AST (transient, per TU) | **No** | **Produces** | Reads | **No** | Yes |
| M7 | **Semantic/Symbol Resolver** | L2 | Name binding, type resolution, ABI sizing/layout via Profile | Resolved symbol/type model | No | Consumes | Reads (ABI) | No | Yes |
| M8 | **Project Database** | L1 | Persist the whole semantic + project + test model; single query surface | **The canonical project model** | No | Stores lowered form | No | No | Yes |
| M9 | **Interface Analyzer** | L3 | Compute testable units, dependencies, stubbable symbols, call graph | Interface model (per unit-under-test) | No | Reads (via DB) | Reads (types) | No | Yes |
| M10 | **Stub Generator** | L3 | Produce stub/mock source for external symbols | Stub artifacts + stub config model | No (emits via Profile) | Reads | **Reads** | **No** | Yes |
| M11 | **Driver Generator** | L3 | Produce the test harness/driver that calls the unit under test | Driver artifacts + harness model | No (emits via Profile) | Reads | **Reads** | **No** | Yes |
| M12 | **Skeleton Generator** | L3 | Produce empty test-case scaffolds for the user/AI to fill | Skeleton artifacts | No | Reads | Reads | No | Yes |
| M13 | **Build/Toolchain Orchestrator** ("Compiler Manager") | L1 | Turn generated sources into an executable via the Toolchain Adapter | Build graph, commands, artifacts | No (delegates to plugin) | No | **Reads (flags)** | No | Yes |
| M14 | **Test Executor** | L3 | Run the executable on a target, feed vectors, capture results | Execution results, raw logs | No (target via plugin) | No | No | No | Yes |
| M15 | **Coverage Engine** | L3 | Instrument + collect + map coverage back to source | Coverage model (per run) | No (provider plugin) | Reads (map) | Reads (instrument rules) | No | Yes |
| M16 | **Report Engine** | L3 | Aggregate results/coverage into reports; delegate formats to exporters | Report model | No | No | No | No | Yes |
| M17 | **Plugin Host** | L1 | Discover, validate, sandbox, and inject plugins | Plugin registry & lifecycles | No | No | No | No | Yes |
| M18 | **Workflow/Pipeline Engine** | L4 | Sequence stages, manage jobs, retries, incremental runs | Pipeline state, job records | No | No | No | No | Yes |
| M19 | **Artifact/Workspace Store** | L1 | Content-addressed storage of generated & build artifacts | Files/artifacts + hashes | No | No | No | No | Yes |
| M20 | **AI Advisor** | Side-car | Optional suggestions/explanations from **read-only** artifacts | Advice records (non-authoritative) | No | Reads snapshots | No (data only) | **Yes (is AI)** | **No** |
| M21 | **Config & Secrets** | L1 | Central configuration, feature flags (incl. `ai.enabled=false`) | Effective configuration | No | No | No | No | Yes |
| M22 | **Telemetry/Logging** | L1 | Structured logs, audit trail, diagnostics | Log/audit stream | No | No | No | No | Yes |

\* M2 Compiler Detector has *heuristics* but no compiler-specific code paths — its rules are data (see `CompilerIntegration.md`).

---

## 4. Answers to the 11 governing questions

**Q1 — What modules exist?** The 23 modules M0–M22 above, plus plugin families (Compiler, Coverage, Export, Target Launcher, and future MISRA/AUTOSAR).

**Q2 — Responsibility of each?** One responsibility per module, tabulated in §3 and detailed in each per-module document.

**Q3 — Which module owns which data?** See the *Owns* column in §3 and the consolidated table in `ProjectDatabase.md §Data Ownership`. Key owners: **Project Database** owns the canonical semantic/project/test model; **Compiler Profile Provider** owns compiler knowledge; **Artifact Store** owns generated files; **Coverage Engine** owns coverage; **Report Engine** owns reports; **AI Advisor** owns only *non-authoritative* advice.

**Q4 — How do modules communicate?** Three sanctioned channels only:
1. **Synchronous interface calls** through DI-injected abstractions (L0 contracts).
2. **The Project Database** as the shared, versioned data plane (read models / DTOs, never leaking internal AST node objects across module boundaries).
3. **A domain event bus** (contracts in L0) for decoupled notifications (`UnitParsed`, `BuildCompleted`, `RunFinished`). No module reaches into another's internals; no shared mutable globals.

**Q5 — Which modules must never depend on each other?**
- **Parser (M6) ⇏ any compiler plugin, DB, generators, build, AI.** Parser sees only tokens, AST contracts, and the Profile abstraction.
- **Any deterministic module (M1–M19) ⇏ AI Advisor (M20).** The dependency is one-way: AI → artifacts.
- **Generators (M10–M12) ⇏ Test Executor / Coverage / Report.** Generation precedes and is independent of running.
- **Compiler Profile Provider (M3) ⇏ Parser/Generators.** It is a passive data source.
- **Report Engine (M16) ⇏ Parser/AST.** Reports consume the DB + results only.
- **Plugins ⇏ each other** (a coverage plugin never depends on a specific compiler plugin; they meet only through contracts).

**Q6 — Which modules are compiler-independent?** All core modules M0–M22 are compiler-independent. Compiler variance is isolated in **Compiler Profiles (data)** + **Toolchain Adapter plugins (behavior)**. The Parser, Semantic Resolver, DB, Interface Analyzer, all three Generators, Test Executor, Coverage, and Report Engine contain **zero** compiler-specific logic.

**Q7 — Which modules use Compiler Profiles?** Preprocessor (M4), Lexer (M5), Parser (M6), Semantic Resolver (M7), Interface Analyzer (M9, for type/ABI facts), Stub Generator (M10), Driver Generator (M11), Skeleton Generator (M12, lightly), Build Orchestrator (M13, for flags/executables), Coverage Engine (M15, for instrumentation constraints), and Compiler Detector (M2, to match). Access is always **through M3** (Profile Provider); no module reads Profile JSON directly.

**Q8 — Which modules use the AST?** Parser (produces), Semantic Resolver (consumes/annotates), and the *lowering* step that writes AST into the DB. Downstream, Interface Analyzer / Generators consume the **DB's lowered symbol model**, not raw AST nodes (AST is transient). See `AST.md §Lifetime`.

**Q9 — Which modules use AI?** Only the **AI Advisor (M20)** and, optionally, thin *advice-surfacing* hooks in the Report Engine and Skeleton Generator (to *display/insert* AI suggestions a user accepted). AI is never in the compute path.

**Q10 — Which modules are deterministic?** All of M0–M19, M21–M22. Given identical inputs (source + Profile + config), they produce byte-identical artifacts and results. Only **M20 AI Advisor** is non-deterministic — and it is optional and side-car.

**Q11 — Which modules must never depend on AI?** **All deterministic modules (M0–M19, M21–M22).** The Parser, Semantic Resolver, DB, Interface Analyzer, all Generators, Build Orchestrator, Test Executor, Coverage, and Report *engine core* must never call AI, must compile/run with the AI subsystem entirely absent, and must never accept AI output as authoritative input.

---

## 5. Cross-cutting principles applied (SOLID etc.)

- **S**RP — one responsibility per module (§3).
- **O**CP — new compilers/coverage/exporters/AI added as **plugins**, no core change.
- **L**SP — every plugin honors its contract fully; the core treats all compiler adapters identically.
- **I**SP — small, role-specific interfaces (`ILexer`, `IToolchainAdapter`, `ICoverageProvider`) instead of god-interfaces.
- **D**IP — modules depend on L0 abstractions; concretes are **injected** (constructor DI + a composition root in the Plugin Host / app bootstrap).
- **DI** — a single composition root wires everything; nothing `new`s a cross-module dependency.
- **Plugin architecture** — see `PluginArchitecture.md`.
- **Separation of concerns / data-driven / compiler-agnostic / AI-optional** — enforced by the dependency rules in `ModuleDependency.md`.

## 6. Document map

| Concern | Document |
|---|---|
| Dependencies & forbidden edges | `ModuleDependency.md` |
| End-to-end import flow (every stage) | `DataFlow.md` |
| Compiler plugins & detection | `CompilerIntegration.md` |
| How the KB/Profile is consumed | `CompilerProfileUsage.md` |
| Parser design (compiler-blind) | `ParserArchitecture.md` |
| AST contracts & lifetime | `AST.md` |
| Canonical data model | `ProjectDatabase.md` |
| Testable-interface computation | `InterfaceAnalysis.md` |
| Stubs / Drivers / Skeletons | `StubGeneration.md`, `DriverGeneration.md`, `SkeletonGeneration.md` |
| Build → run → coverage | `TestExecution.md`, `Coverage.md` |
| Reporting & exporters | `ReportEngine.md` |
| Optional AI | `AIIntegration.md` |
| Plugin system | `PluginArchitecture.md` |
| Scalability & roadmap | `FutureRoadmap.md` |
