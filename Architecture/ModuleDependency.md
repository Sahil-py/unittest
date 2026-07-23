# Module Dependency Rules

Defines the allowed and **forbidden** dependency edges, the layering contract, and how modules communicate. This is the file a reviewer uses to reject a PR that violates the architecture.

---

## 1. Dependency direction (the one law)

> **All dependencies point toward L0 Contracts. Nothing depends "outward" toward plugins or AI.**

```
Clients ─▶ App API ─▶ L4 Workflow ─▶ L3 Domain Services ─▶ L2 Frontend ─▶ L1 Platform ─▶ L0 Contracts
                                                                                            ▲
Plugins ────────────────────────────────────────────────────────────────────────────────┘ (implement L0)
AI Advisor ───────────────────────────────────────────────────────────────────────────────┘ (reads L0 DTOs)
```

A higher layer may depend on a lower layer **through interfaces**. A lower layer must **never** reference a higher layer type. Peers within L3 do **not** depend on each other directly — they meet through the **Project Database** and the **event bus**.

---

## 2. Allowed dependency matrix (▲ = may depend on)

| depends ↓ / on → | Contracts | ProfileProvider | ProjectDB | Frontend (Lex/Parse/Sem) | InterfaceAnalyzer | Generators | BuildOrch | Executor | Coverage | Report | PluginHost | AI |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| **Workflow (L4)** | ▲ | ▲ | ▲ | ▲ | ▲ | ▲ | ▲ | ▲ | ▲ | ▲ | ▲ | ▲(opt) |
| **Frontend** | ▲ | ▲ | — | (internal only) | — | — | — | — | — | — | — | ✗ |
| **InterfaceAnalyzer** | ▲ | ▲ | ▲ | — | — | — | — | — | — | — | — | ✗ |
| **Generators** | ▲ | ▲ | ▲ | — | ▲ | — | — | — | — | — | — | ✗ |
| **BuildOrchestrator** | ▲ | ▲ | ▲ | — | — | — | — | — | — | — | ▲(adapter) | ✗ |
| **Executor** | ▲ | — | ▲ | — | — | — | ▲(artifacts) | — | — | — | ▲(launcher) | ✗ |
| **Coverage** | ▲ | ▲ | ▲ | — | — | — | ▲ | ▲ | — | — | ▲(provider) | ✗ |
| **Report** | ▲ | — | ▲ | — | — | — | — | — | ▲ | — | ▲(exporter) | ✗ |
| **ProfileProvider** | ▲ | — | — | — | — | — | — | — | — | — | — | ✗ |
| **ProjectDB** | ▲ | — | — | — | — | — | — | — | — | — | — | ✗ |
| **PluginHost** | ▲ | — | — | — | — | — | — | — | — | — | — | ✗ |
| **AI Advisor** | ▲(DTOs) | — | ▲(read-only) | — | — | — | — | — | ▲(read) | ▲(read) | — | — |

`✗` = **forbidden edge**. `—` = no dependency. `▲(x)` = only via the named abstraction.

---

## 3. Forbidden edges (hard rules — enforce in CI with an architecture test)

1. **Parser ⇏ {any Compiler plugin, ProjectDB, Generators, BuildOrchestrator, Executor, Coverage, Report, AI}.**
   The Parser's *entire* dependency surface is: `TokenStream`, `IAstFactory`/AST contracts, `ICompilerProfile` (abstraction). It must compile in a test project that references only L0 + ProfileProvider.
2. **No deterministic module ⇒ AI.** Grep-able rule: no `using`/`import` of the AI namespace anywhere in M0–M19, M21–M22.
3. **ProfileProvider / ProjectDB / PluginHost ⇏ anything above L1.** They are leaves.
4. **Generators ⇏ Executor/Coverage/Report.** Generation is upstream and standalone.
5. **Report ⇏ Frontend/AST.** Reporting reads DB + results only.
6. **Plugin ⇏ Plugin.** Compiler, coverage, export, launcher plugins never reference each other; they compose only through L0 contracts and the DB.
7. **Any module ⇏ a concrete plugin type.** Only `PluginHost` resolves concretes; everyone else receives an **interface** via DI.
8. **No module reaches into another module's internal storage.** Cross-module data moves as **DTOs/read-models** or via the **event bus**, never by exposing internal AST/EF/ORM entities.

---

## 4. Module interaction diagram (control + data)

```
                         ┌───────────────────────────────────────────────┐
                         │            Workflow / Pipeline Engine          │  (orchestrates; owns no domain data)
                         └───┬───────┬───────┬────────┬────────┬─────────┘
        detect/select       │       │       │        │        │
   ┌─────────────┐   parse  ▼  lower ▼ analyze▼ gen   ▼ build  ▼ run/cover/report
   │ Scanner+    │   ┌──────────┐  ┌────────┐ ┌───────────┐ ┌──────────┐ ┌──────────────┐
   │ Detector    │──▶│ Frontend │─▶│ Project│─│ Interface │─│Generators│─│Build▶Exec▶Cov│─▶Report
   └─────┬───────┘   │(Lex/Parse│  │Database│ │ Analyzer  │ │(Stub/Drv │ │  Orchestr.   │
         │           │ /Semantic)│ │(canon. │ │           │ │ /Skeleton)│ └──────┬───────┘
         ▼           └────┬─────┘  │ model) │ └─────┬─────┘ └────┬─────┘        │
   ┌───────────┐          │        └───▲────┘       │            │              │
   │  Compiler │          │reads        │ reads      │reads       │reads         │reads
   │  Profile  │◀─────────┴─────────────┴────────────┴────────────┴──────────────┘
   │  Provider │  (single access point to the Knowledge Base data)
   └───────────┘
        ▲                                Plugin Host injects: ToolchainAdapter, CoverageProvider,
        │ loads validated JSON            TargetLauncher, Exporter into Build/Exec/Cov/Report
   Compiler Knowledge Base (data)         ────────────────────────────────────────────────
   CompilerProfiles/<Compiler>/*.json     AI Advisor (optional) reads DB/results/coverage snapshots ─▶ advice
```

Data plane = **Project Database** (everything is written to and read from it between stages). Control plane = **Workflow Engine** (decides *when* each stage runs; holds no domain data).

---

## 5. Communication mechanisms (and when to use each)

| Mechanism | Use for | Rules |
|---|---|---|
| **DI interface call** | Direct, synchronous request/response between adjacent layers | Callee is always an L0 interface; concrete injected at composition root |
| **Project Database** | Handing large structured results between L3 stages | Cross a boundary as a **read model/DTO**, never as an internal ORM/AST entity |
| **Domain event bus** | Fan-out notifications, incremental invalidation, progress | Events are immutable L0 records: `ProjectImported`, `UnitParsed`, `InterfaceComputed`, `ArtifactsGenerated`, `BuildCompleted`, `RunFinished`, `CoverageUpdated` |
| **Artifact Store handle** | Passing generated files/executables | Pass a content-addressed `ArtifactRef`, not raw paths/bytes |

**Never**: shared mutable statics, singletons with hidden state, or passing a live AST across an L3 boundary.

---

## 6. Determinism & AI-isolation invariants (testable)

- **Invariant D1 (Reproducibility):** `run(sourceSet, profileId, config)` twice ⇒ identical artifact hashes and identical result records. CI runs the pipeline twice and diffs hashes.
- **Invariant D2 (AI-absence):** With the AI plugin uninstalled and `ai.enabled=false`, the full import→report pipeline succeeds and produces the *same* deterministic outputs as with AI installed. CI runs both configurations.
- **Invariant D3 (Parser purity):** The Parser assembly references only `{Contracts, ProfileProvider}`. Enforced by a project-reference allow-list test.
- **Invariant D4 (No outward edges):** An architecture unit test (e.g. NetArchTest / ArchUnit-style) asserts the forbidden edges in §3.

---

## 7. Composition root

A single **Composition Root** (in the application bootstrapper, not in any domain module) builds the DI container:
1. Load `Config` (incl. `ai.enabled`).
2. Start `PluginHost`; discover & validate plugins (Compiler, Coverage, Export, Launcher, AI?).
3. Register L1 platform services (ProfileProvider, ProjectDB, ArtifactStore).
4. Register L2/L3 services against their interfaces.
5. Register the selected plugin implementations for the active project's compiler/target.
6. Register `AI Advisor` **only if** `ai.enabled && an AI provider plugin is present`.
7. Hand the wired `IApplicationApi` to the client.

No domain module constructs its own dependencies; all arrive by constructor injection.
