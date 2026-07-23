# Consolidated Diagrams

Architecture, dependency, and interaction diagrams in one place (ASCII, source-controllable). Detailed variants live in the per-topic docs.

---

## 1. Architecture (layered)

```
┌──────────────────────────── CLIENTS (CLI / UI / CI) ─────────────────────────────┐
│                              IApplicationApi (façade)                             │
└───────────────────────────────────────▲──────────────────────────────────────────┘
                                         │
 L4 ORCHESTRATION      ┌─────────────────┴───────────────────┐
                       │   Workflow / Pipeline Engine         │
                       └─────────────────┬───────────────────┘
 L3 DOMAIN SERVICES   ┌───────┬──────────┼───────────┬───────────┬──────────┬────────┐
                      │Project│Interface │Stub/Driver │Build      │Coverage  │Report  │
                      │Import │Analysis  │/Skeleton   │+Executor  │Engine    │Engine  │
                      └───┬───┴────┬─────┴─────┬──────┴─────┬─────┴────┬─────┴───┬────┘
 L2 FRONTEND          ┌───┴────────┴───────────┴──┐         │          │         │
                      │Preproc│Lexer│Parser│Semantic│        │          │         │
                      └───────────────┬───────────┘         │          │         │
 L1 PLATFORM     ┌──────────┬─────────┴────┬──────────┬─────┴──┬───────┴───┬─────┴───┐
                 │Profile   │Project        │Toolchain │Plugin  │Artifact   │Config/  │
                 │Provider  │Database        │Orchestr. │Host    │Store      │Log      │
                 └────┬─────┴───────────────┴──────────┴───┬────┴───────────┴─────────┘
 L0 CONTRACTS    ┌────┴────────────────────────────────────┴──────────────────────────┐
                 │ Interfaces · DTOs · AST contracts · Profile schema · Events · Result │
                 └─────────────────────────────────────────────────────────────────────┘
        ▲ implements                                             ▲ reads-only (optional)
 ┌──────┴─────────────────────────────┐             ┌────────────┴─────────────────┐
 │ PLUGINS: Compiler · Launcher ·      │             │ AI SUBSYSTEM (optional):     │
 │ Coverage · Export · MISRA/AUTOSAR   │             │ AI Advisor + IAiProvider     │
 └─────────────────────────────────────┘             └───────────────────────────────┘
                     ▲
        Compiler Knowledge Base (data)  CompilerProfiles/<Compiler>/*.json
```

---

## 2. Dependency direction (must always point inward)

```
Clients → App API → Workflow(L4) → Domain(L3) → Frontend(L2) → Platform(L1) → Contracts(L0)
Plugins ─────────────────────────────────────────────────────────────────────▶ Contracts(L0)   (implement)
AI Advisor ──────────────── reads DTO snapshots ─────────────────────────────▶ Contracts(L0)   (read-only)

FORBIDDEN (✗):
  Parser ✗▶ {Compiler plugin, DB, Generators, Build, Executor, Coverage, Report, AI}
  {any deterministic module} ✗▶ AI
  Generators ✗▶ {Executor, Coverage, Report}
  Report ✗▶ {Frontend, AST}
  Plugin ✗▶ Plugin
  {any module} ✗▶ concrete plugin type   (only PluginHost resolves concretes)
```

---

## 3. Import pipeline (interaction)

```
Import ─▶ Scanner ─▶ Detector ─▶ ProfileProvider ─▶ Preproc ─▶ Lexer ─▶ Parser ─▶ Semantic
                        │             │(ICompilerProfile)                    │(AST)      │
                        │             └──────────── read by 5,6,7,8,10,11,14,16 ─────────┘
                        ▼                                                                 ▼
                    ProfileRef                                                   Lower into DB
                                                                                          │
 DB ─▶ Interface Analysis ─▶ Stub/Driver/Skeleton Gen ─▶ Build(Toolchain plugin) ─▶ Executable
                                                                                          │
 Executable ─▶ Test Executor(Launcher plugin) ─▶ Coverage(provider) ─▶ Report(exporters) ─▶ artifacts
                                                                                          │
                              Project Database (data plane, written/read at every arrow)  │
                              AI Advisor (optional) reads snapshots ──▶ AdviceRecord ◀─────┘ (user accepts)
```

---

## 4. Data ownership (who writes what)

```
Compiler KB (JSON) ── owned by ▶ Compiler Profile Provider (immutable ICompilerProfile)
Canonical model    ── owned by ▶ Project Database  (functions/types/globals/macros/refs/callgraph/tests/results)
Generated files    ── owned by ▶ Artifact Store   (content-addressed; DB holds refs)
Coverage model     ── owned by ▶ Coverage Engine  (→ DB)
Reports            ── owned by ▶ Report Engine     (→ artifacts)
Advice (non-auth)  ── owned by ▶ AI Advisor        (→ AdviceRecord in DB, tagged)
Plugin registry    ── owned by ▶ Plugin Host
Config/flags       ── owned by ▶ Config
AST (transient)    ── owned by ▶ Parser → consumed by Semantic → Lowering, then discarded
```

---

## 5. Key interfaces (index — full signatures in the topic docs)

```
Compiler:   ICompilerPlugin, ICompilerProfile, IToolchainAdapter, ICompilerDetector, IEmitDialect
Profile:    ICompilerProfileProvider
Frontend:   ILexer, IParser, IExtensionResolver, IAstNode, IAstVisitor, IAstFactory, ISemanticResolver
Data:       IProjectDatabase (revisions, query, impact, snapshot)
Analysis:   IInterfaceAnalyzer
Generation: IStubGenerator, IDriverGenerator, ISkeletonGenerator
Build/Run:  IBuildOrchestrator, ITestExecutor, ITargetLauncher
Coverage:   ICoverageEngine, ICoverageProvider
Report:     IReportEngine, IExporter
Plugins:    IPlugin, IPluginHost, IPluginContext
AI (opt):   IAiAdvisor, IAiProvider
App:        IApplicationApi (façade), IWorkflowEngine
```

---

## 6. Determinism / AI-isolation invariants (CI-enforced)

```
D1 Reproducibility  : run twice ⇒ identical artifact hashes + result records
D2 AI-absence       : ai.enabled=false & AI plugin removed ⇒ full pipeline OK, same outputs
D3 Parser purity    : Parser references only {Contracts, ProfileProvider}
D4 No outward edges : architecture test asserts the ✗ edges in §2
```
