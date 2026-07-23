# Proposed Source Folder Structure

A physical layout that **enforces the dependency rules** by project boundaries (so a forbidden reference fails to compile). Language-neutral; shown in a .NET-style solution because the existing product is C#/.NET (a Python or C++ core would mirror the same package boundaries). One assembly/package per box; references flow **downward only**.

```
CanDoIt/
├─ src/
│  ├─ CanDoIt.Contracts/                # L0 — interfaces, DTOs, AST contracts, Profile schema, events
│  │                                    #      DEPENDS ON: nothing
│  │
│  ├─ CanDoIt.Platform.ProfileProvider/ # L1 — loads/validates/serves ICompilerProfile from the KB
│  ├─ CanDoIt.Platform.ProjectDatabase/ # L1 — canonical model, revisions, query, impact graph
│  ├─ CanDoIt.Platform.ArtifactStore/   # L1 — content-addressed artifact storage
│  ├─ CanDoIt.Platform.PluginHost/      # L1 — discovery/validation/isolation/DI registration
│  ├─ CanDoIt.Platform.Config/          # L1 — config, feature flags (ai.enabled)
│  ├─ CanDoIt.Platform.Telemetry/       # L1 — logging/audit
│  │                                    #      DEPENDS ON: Contracts
│  │
│  ├─ CanDoIt.Frontend.Preprocessor/    # L2 — includes/macros/conditionals (uses Profile)
│  ├─ CanDoIt.Frontend.Lexer/           # L2 — tokens (uses Profile keyword table)
│  ├─ CanDoIt.Frontend.Parser/          # L2 — AST  ⚠ references ONLY {Contracts, ProfileProvider}
│  ├─ CanDoIt.Frontend.Semantic/        # L2 — name/type/ABI resolution (uses Profile.Abi)
│  │                                    #      DEPENDS ON: Contracts, ProfileProvider
│  │
│  ├─ CanDoIt.Domain.ProjectImport/     # L3 — Scanner + Detector + lowering orchestration
│  ├─ CanDoIt.Domain.InterfaceAnalysis/ # L3
│  ├─ CanDoIt.Domain.Generation/        # L3 — Stub/Driver/Skeleton generators (use IEmitDialect)
│  ├─ CanDoIt.Domain.Build/             # L3 — Build/Toolchain Orchestrator
│  ├─ CanDoIt.Domain.Execution/         # L3 — Test Executor
│  ├─ CanDoIt.Domain.Coverage/          # L3 — Coverage Engine
│  ├─ CanDoIt.Domain.Reporting/         # L3 — Report Engine
│  │                                    #      DEPENDS ON: Contracts, ProjectDatabase, ProfileProvider
│  │                                    #      MUST NOT reference: each other, Frontend, AI, concrete plugins
│  │
│  ├─ CanDoIt.Orchestration.Workflow/   # L4 — pipeline engine, jobs, incremental invalidation
│  │                                    #      DEPENDS ON: Contracts + L3 service interfaces
│  │
│  ├─ CanDoIt.App/                       # Composition Root + IApplicationApi façade
│  │                                    #      the ONLY project that wires concretes via DI
│  │
│  └─ CanDoIt.Ai/                        # Optional side-car
│     ├─ CanDoIt.Ai.Advisor/            #      reads snapshots, emits AdviceRecord
│     └─ CanDoIt.Ai.Contracts/          #      IAiAdvisor, IAiProvider   (DEPENDS ON: Contracts only)
│
├─ plugins/                             # each plugin = its own package, references Contracts ONLY
│  ├─ compilers/
│  │  ├─ CanDoIt.Plugin.Compiler.Tasking/   # IToolchainAdapter + Detector + EmitDialect (+ KB ref)
│  │  ├─ CanDoIt.Plugin.Compiler.Gcc/
│  │  ├─ CanDoIt.Plugin.Compiler.Iar/       # ... Clang, Msvc, Ti, GreenHills, Keil
│  ├─ launchers/
│  │  ├─ CanDoIt.Plugin.Launcher.HostProcess/
│  │  ├─ CanDoIt.Plugin.Launcher.Simulator/
│  │  ├─ CanDoIt.Plugin.Launcher.Debugger/
│  ├─ coverage/
│  │  ├─ CanDoIt.Plugin.Coverage.Gcov/
│  │  ├─ CanDoIt.Plugin.Coverage.SourceInstrument/
│  ├─ exporters/
│  │  ├─ CanDoIt.Plugin.Export.Html/  ├─ .Junit/  ├─ .Pdf/  ├─ .Cobertura/
│  ├─ ai/
│  │  ├─ CanDoIt.Plugin.Ai.LocalModel/  ├─ CanDoIt.Plugin.Ai.HostedApi/
│  └─ (future) analysis/  standards/       # MISRA, CERT, ISO 26262, DO-178C, AUTOSAR
│
├─ CompilerProfiles/                    # The Knowledge Base (DATA — source of truth, NOT regenerated)
│  ├─ Tasking/  { compiler_profile.json, compiler_flags.json, linker_flags.json,
│  │             predefined_macros.json, keywords.json, pragmas.json, attributes.json,
│  │             data_types.json, memory_qualifiers.json, intrinsic_functions.json,
│  │             parser_notes.md, runtime.md, linker.md, build_process.md,
│  │             include_search.md, missing_information.md, examples/ }
│  ├─ Gcc/  Iar/  Ti/ ...               # same schema per compiler
│  └─ _schema/                          # JSON schema + Profile Conformance Test Kit
│
├─ tests/
│  ├─ architecture/                     # NetArchTest-style: asserts forbidden edges (D3, D4)
│  ├─ unit/                             # per-module (Parser tested with a FAKE IExtensionResolver)
│  ├─ determinism/                      # runs pipeline twice, diffs artifact hashes (D1)
│  └─ ai-absence/                       # runs with ai.enabled=false + AI plugin removed (D2)
│
└─ Architecture/                        # these design documents
```

## How the layout enforces the rules
- **Parser project** declares references to only `Contracts` + `ProfileProvider`; adding any other reference **breaks the build** → Invariant D3 is structural, not just documented.
- **Domain (L3) projects** cannot reference each other or Frontend/AI → forbidden edges are unbuildable.
- **Plugins** reference only `Contracts`; they physically cannot see core internals or each other (PL1).
- **Only `CanDoIt.App`** (composition root) references concretes → DIP + single wiring point.
- **AI packages** are separable; removing them from the solution still builds & runs the core → AI-Optional.
- **`CompilerProfiles/`** is data, versioned alongside code but consumed only through the Provider.
