# Ownership Matrix

> **Version:** 1.1
> **Modified because:** Accepted Finding **AR-15 — Diagnostic Entity**
> **Reason:** The new `Diagnostic` entity needs an explicit ownership record. It is the **one entity with many producers**, so its ownership rule is stated as a deliberate exception to OI1 rather than left ambiguous.
> **Backward Compatibility:** **Additive.** No existing ownership changes. `Struct`/`Union` keep their owner (Semantic Resolver); only the *layout computation* is delegated to a strategy (AR-17) — ownership of the entity is unchanged.
> **Migration Notes:** See [MigrationNotes.md](../MigrationNotes.md#ar-15--diagnostic-entity).

Which module **owns** (is the authoritative producer/writer of) each entity, who else **produces** into it, and who **consumes** it. Owner names are the modules from `../Architecture/SystemOverview.md`. "Owner" = the single module responsible for an entity's correctness and lifecycle; other producers may append via well-defined relationships but never override the owner's authority.

Rule: **exactly one owner per entity.** Consumers depend on the entity through the Project Database read models, never on the owner module directly (per `Architecture/ModuleDependency.md`).

---

## 1. Ownership table

| Entity | **Owner module** | Secondary producers | Primary consumers | Persisted in |
|---|---|---|---|---|
| Project | Project Database | Project Scanner (create) | All modules | Project DB |
| File | Project Scanner | — | Preprocessor, Parser, Coverage, Reports | Project DB |
| Include | Preprocessor | — | TU assembly, Interface Analyzer, incremental | Project DB |
| TranslationUnit | Preprocessor/Parser | Semantic Resolver (symbols), Lowering | Interface Analyzer, Generators, incremental | Project DB |
| CompilerProfile | **Compiler Profile Provider** | KB authors (offline) | Preproc, Lexer, Parser, Resolver, Analyzer, Generators, Build, Coverage, Detector | Provider (KB, external) |
| BuildConfiguration | Project Scanner/Detector | User/UI | Preproc, Parser, Build Orchestrator, Coverage | Project DB |
| Type (+ all subtypes) | **Semantic Resolver** | — | Interface Analyzer, Generators, Reports, AI | Project DB (interned) |
| PrimitiveType | Semantic Resolver | — | Generators (boundaries), Analyzer | Project DB |
| PointerType | Semantic Resolver | — | Generators (marshaling), Analyzer (direction) | Project DB |
| ArrayType | Semantic Resolver | — | Generators (buffers) | Project DB |
| FunctionPointerType | Semantic Resolver | — | Stub Gen (indirect), Driver Gen | Project DB |
| Struct | Semantic Resolver | — | Generators (layout), Reports | Project DB |
| Union | Semantic Resolver | — | Generators, Reports | Project DB |
| Enum | Semantic Resolver | — | Skeleton/Driver Gen (partitions), Reports | Project DB |
| Typedef | Semantic Resolver | — | Reports/AI (names), Generators (canonical) | Project DB |
| Symbol | Semantic Resolver | — | Interface Analyzer, Generators, Reports | Project DB |
| Variable | Semantic Resolver | — | Interface Analyzer, Generators, Reports | Project DB |
| Parameter | Semantic Resolver | User (direction override) | Interface Analyzer, Generators | Project DB |
| Function | Semantic Resolver | — | Interface Analyzer, Generators, Coverage, Reports | Project DB |
| Statement | Parser (structure) | Semantic Resolver (annotate) | Coverage, Reports | Project DB |
| Expression | Parser (structure) | Semantic Resolver (types) | Coverage (MC-DC), Analyzer | Project DB |
| CallSite | Semantic Resolver | — | Interface Analyzer (call graph/stubs), Reports | Project DB |
| Macro | Preprocessor | — | Reports/AI, test authoring, incremental | Project DB |
| Dependency | **Interface Analyzer** | — | Stub Generator, Build Orchestrator, Reports | Project DB |
| Reference | Semantic Resolver | — | Interface Analyzer (I/O classification), incremental, Reports | Project DB |
| TestEnvironment | **Interface Analyzer** | Generators (fill), User/AI (cases) | Build, Executor, Reports | Project DB |
| Stub | **Stub Generator** | — | Driver, Executor, Reports | DB (model) + Artifact Store (source) |
| Driver | **Driver Generator** | — | Build Orchestrator, Executor | DB (model) + Artifact Store (source) |
| SkeletonTest | **Skeleton Generator** | — | UI, AI Advisor, test authoring | DB (+ scaffold artifact) |
| TestCase | Test authoring (User/UI) | AI-accepted promotion | Driver, Executor, Reports | Project DB |
| TestExecution | **Test Executor** | — | Coverage, Reports, AI (read) | DB (+ logs artifact) |
| CoverageResult | **Coverage Engine** | — | Reports, AI (read), UI highlight | DB (+ raw/map artifacts) |
| Report | **Report Engine** | Export plugins (render) | UI, CI, auditors | DB (+ format artifacts) |
| AIContext | **AI Advisor** | — | UI (surface), test authoring (accept) | Project DB (non-authoritative) |
| **Diagnostic** *(v1.1)* | **Project Database** (persists) — see **OI6** | **Many:** Preprocessor, Parser, Semantic Resolver, Interface Analyzer, Generators, Build Orchestrator (normalizes Toolchain output), Test Executor, Coverage Engine, Profile Provider, Plugin Host. **Never the AI Advisor.** | Report Engine, UI, Workflow Engine (stage gating), CI exporters, AI Advisor (read-only) | Project DB (+ `rawArtifact` in Artifact Store) |

---

## 2. Ownership by module (inverse view)

| Module | Owns |
|---|---|
| **Project Database** | Project (aggregate/anchor) |
| **Project Scanner** | File, BuildConfiguration (drafts) |
| **Compiler Profile Provider** | CompilerProfile |
| **Preprocessor** | Include, Macro, (co-owns) TranslationUnit |
| **Parser** | Statement, Expression (structure), (co-owns) TranslationUnit |
| **Semantic Resolver** | Type (+ all subtypes), Symbol, Variable, Parameter, Function, CallSite, Reference |
| **Interface Analyzer** | Dependency, TestEnvironment |
| **Stub Generator** | Stub |
| **Driver Generator** | Driver |
| **Skeleton Generator** | SkeletonTest |
| **Test authoring (User/UI)** | TestCase |
| **Test Executor** | TestExecution |
| **Coverage Engine** | CoverageResult |
| **Report Engine** | Report |
| **AI Advisor** | AIContext |
| **Project Database** *(v1.1)* | Diagnostic (persists; produced by many, **never** by AI) |

---

## 3. Ownership invariants
- **OI1 — Single writer:** only the owner may create/update an entity's authoritative fields; others append through defined relationships (e.g. Generators add `Stub`/`Driver` refs to a `TestEnvironment` the Interface Analyzer owns).
- **OI2 — Compiler knowledge is owned solely by the Profile Provider.** No other module owns compiler-specific data; they own *neutral facts* derived from it.
- **OI3 — AI owns only non-authoritative data.** `AIContext`/advice is `authoritative=false`; promotion to `TestCase` transfers ownership to test authoring and flips authority to true.
- **OI4 — Artifacts vs models:** owners of generated entities (Stub/Driver/Report/TestExecution/CoverageResult) own the neutral *model* in the DB; byte payloads live in the Artifact Store by reference.
- **OI5 — Revision discipline:** every write happens within a revision; ownership does not permit in-place mutation of published records (see `VersioningStrategy.md`).
- **OI6 — `Diagnostic` is the one deliberate many-producer entity (v1.1, AR-15).** Every pipeline stage can raise a diagnostic, so a single *owning producer* would be a fiction. Instead: the **Project Database owns persistence and identity**, the **producing module is recorded** in `producedBy` + `origin`, and **all producers must emit through the one normalization path** (`Diagnostic.md §Deterministic normalization`). Two hard rules keep this from becoming a loophole: (a) **no module may define its own error shape** — `Diagnostic` is the only one; (b) **the AI Advisor may never produce a `Diagnostic`** — AI output is advice (`AIContext`, `authoritative=false`), which preserves both AI isolation (OI3) and the determinism of the diagnostic set.
