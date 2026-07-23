# CAN Do It — Internal Data Model (IDM)

> **Version:** 1.1
> **Modified because:** Accepted Findings **AR-15** (Diagnostic Entity), **AR-21** (Per-TU Build Configuration), **AR-17** (Compiler Layout Strategy), **AR-08** (Graph Traversal Contract).
> **Reason:** Close the four accepted gaps from the pre-implementation architecture review: a dangling `Ref<Diagnostic>`; a build model that could not represent per-file compile commands; a layout algorithm hard-coded in the compiler-independent core; and cyclic graphs with no mandated traversal guard.
> **Backward Compatibility:** **Fully additive — MINOR bump (1.0 → 1.1).** One new entity (`Diagnostic`), two new value objects (`CompileCommand`, `LayoutRules`), and new **optional** fields. No entity renamed, no field removed, no type or cardinality changed, no id scheme broken (the TU `#variantKey` suffix is omitted for the default variant, so v1.0 ids are byte-identical). v1.0 records load unchanged.
> **Migration Notes:** See [MigrationNotes.md](../MigrationNotes.md). **No data migration is required.**

The **shared vocabulary** every module speaks: Parser, Semantic Resolver, Interface Analyzer, Generators (Stub/Driver/Skeleton), Build Orchestrator, Test Executor, Coverage Engine, Report Engine, AI Advisor, and the UI. The IDM is the *nouns* of the system; the modules are the *verbs*.

> This document set specifies **data only** — no implementation, no parser code. It is bound to the finalized architecture in `../Architecture/` and does **not** redesign it. Entity owners here are the exact modules from `Architecture/SystemOverview.md`; the persisted entities correspond to `Architecture/ProjectDatabase.md`.

---

## 1. Prime directives

1. **Compiler independent.** No entity encodes TASKING/GCC/IAR/MSVC/TI/GHS/Keil concepts. All compiler-specific facts live **only** inside `CompilerProfile` (data), and any residual compiler flavor on other entities is confined to a neutral `metadata` bag whose *values* came from a profile. See `CompilerProfile.md`.
2. **Parser independent.** Any parser (libclang, Tree-sitter, a GCC plugin, a future parser) can **populate** the IDM; the model never assumes a particular parser's node shapes. Parsers write `Symbol`/`Type`/`Function`/… ; they do not impose their AST.
3. **AI independent.** No entity requires AI to exist or be valid. AI only reads snapshots and writes `AIContext`/advice, which is always non-authoritative.
4. **Storage independent.** Entities define *logical* shape, not tables. They serialize to canonical JSON and can persist in any store (embedded DB, files, columnar).
5. **Thread safe.** Entities are **immutable after publish** within a `revision`. Mutation = produce a new version in a new revision. Readers never see torn state.
6. **Serializable & future proof.** Every entity is a plain data record with a `schemaVersion`; evolution rules are in `VersioningStrategy.md`.

---

## 2. Shared conventions (referenced by every entity file — not repeated there)

### 2.1 Common envelope fields
Every top-level entity carries these unless stated otherwise:

| Field | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `id` | `EntityId` (string) | Stable unique identifier (see §2.3) | No | Yes | — | `"fn:proj_a/src/util.c/checksum"` |
| `schemaVersion` | `SemVer` (string) | IDM schema version this record conforms to | No | Yes | current | `"1.0.0"` |
| `revision` | `RevisionId` (string) | The project revision that produced/last-updated this record | No | Yes | — | `"rev_2026_0007"` |
| `producedBy` | `ModuleId` (enum) | Module that authored this record (audit) | No | Yes | — | `"SemanticResolver"` |
| `metadata` | `map<string,JsonValue>` | Neutral extension bag (profile-derived facts, tool notes) | Yes | No | `{}` | `{"placement":"near"}` |
| `authoritative` | `bool` | `false` only for AI-originated data | No | Yes | `true` | `true` |

### 2.2 Canonical field types (neutral — no language/compiler binding)
`string`, `bool`, `int`(64-bit signed), `uint`, `decimal`, `timestamp`(ISO-8601 UTC), `duration`(ms), `enum<...>`, `EntityId`, `Ref<Entity>`(an `EntityId` typed to a target), `list<T>`, `map<K,V>`, `JsonValue`, `SourceSpan`, `Hash`(content hash string), `SemVer`.

`SourceSpan` = `{ fileRef: Ref<File>, startLine:int, startCol:int, endLine:int, endCol:int, byteStart:uint, byteEnd:uint }` — the universal way any entity points back to source (used by coverage, reports, references).

### 2.3 Unique identifiers
- IDs are **opaque, stable strings**. Format is `"<kind>:<scope-path>[#disambiguator]"`, e.g. `"struct:proj_a/inc/io.h/Ifx_CTRLA"`, `"tc:env_17/case_003"`.
- IDs are **deterministic** where the source is deterministic (derived from stable scope + name + signature hash), so re-import of unchanged source yields identical IDs (supports incremental diffing and `Architecture` Invariant D1 reproducibility).
- IDs are **never reused** across different logical entities; renames create a new ID and a `Reference` trail.

### 2.4 Serialization
- **Canonical JSON** (stable key order, UTF-8, normalized numbers) is the interchange form; a record's JSON is content-hashable for caching.
- Large/opaque payloads (generated source, executables, raw coverage) are **not inlined**; they live in the Artifact Store and are referenced by `ArtifactRef` (a `Hash`).
- Optional binary encodings (e.g. protobuf) may mirror the JSON schema 1:1 for performance; JSON remains the source-of-truth schema.

### 2.5 Persistence
- Authoritative entities persist in the **Project Database** (`Architecture/ProjectDatabase.md`), **revision-scoped**.
- Byte payloads persist in the **Artifact Store** (content-addressed); the DB holds `ArtifactRef`s.
- `CompilerProfile` persists as versioned KB data served by the **Compiler Profile Provider** (read-only to everyone else).

### 2.6 Thread-safety & lifecycle model
- **Draft → Validated → Published → Superseded/Retired.** Only *Published* records are visible to consumers; publication is atomic per revision.
- Records are immutable once Published; an update publishes a new version in a new revision, and the prior version becomes *Superseded* (retained for history/traceability).
- No entity holds live cross-module object references — only `Ref<>` IDs — so any thread/process can read a snapshot safely.

### 2.7 Validation
Each entity lists specific rules. Universal rules: `id` unique within its kind + revision; all `Ref<>` must resolve within the same revision (or be explicitly `external`); `schemaVersion` ≤ engine's supported version; `authoritative=false` entities may never be referenced by an authoritative entity as a hard dependency.

> **(v1.1)** The "all `Ref<>` must resolve" rule now genuinely holds: in v1.0, `Ref<Diagnostic>` pointed at an entity that did not exist (AR-15). It does now.

### 2.8 Graph traversal (v1.1, AR-08) — binding on every consumer
The IDM is deliberately **cyclic**: recursion in the call graph, self-referential and mutually-recursive types, `Symbol.aliasOf` chains, and mutually-including headers. Cycles are *normal C*, not errors.

**Any module walking the Call, Reference, Type, Statement, Expression, or Include graph MUST use the shared traversal service** and honor its six rules — visited set, explicit depth bound, **iterative (never language-recursive)** walk, cycle-as-data, deterministic successor order, and a node budget. Hand-rolled recursive walks over these graphs are forbidden and are rejected by an architecture test.

The full contract is normative and lives in [`../Architecture/GraphTraversalContract.md`](../Architecture/GraphTraversalContract.md). It adds **no entity and no field** — it constrains behavior only, which is why v1.1 needs no schema change for it.

---

## 3. Entity index

### Project structure
| Entity | Purpose | Owner module |
|---|---|---|
| [Project](Project.md) | Root aggregate for one testing project | Project Database |
| [File](File.md) | A source/header/asm/lib file on disk | Project Scanner → DB |
| [Include](Include.md) | A resolved `#include` edge between files | Preprocessor |
| [TranslationUnit](TranslationUnit.md) | One compiled unit (root file + include closure) | Preprocessor/Parser → DB |
| [CompilerProfile](CompilerProfile.md) | Compiler knowledge (the ONLY compiler-specific entity) | Compiler Profile Provider |
| [BuildConfiguration](BuildConfiguration.md) | Neutral build intent (defines, includes, capabilities, profile ref) | Project Scanner/Detector → DB |

### Type system
| Entity | Purpose | Owner |
|---|---|---|
| [Type](Type.md) | Abstract base for all types | Semantic Resolver |
| [PrimitiveType](PrimitiveType.md) | Built-in scalar (int/float/bool/char/void…) | Semantic Resolver |
| [PointerType](PointerType.md) | Pointer to a pointee type | Semantic Resolver |
| [ArrayType](ArrayType.md) | Fixed/variable array | Semantic Resolver |
| [FunctionPointerType](FunctionPointerType.md) | Pointer to a function signature | Semantic Resolver |
| [Struct](Struct.md) | Record with fields | Semantic Resolver |
| [Union](Union.md) | Overlapping-field record | Semantic Resolver |
| [Enum](Enum.md) | Enumeration + constants | Semantic Resolver |
| [Typedef](Typedef.md) | Named alias for a type | Semantic Resolver |

### Symbols & code
| Entity | Purpose | Owner |
|---|---|---|
| [Symbol](Symbol.md) | Identity/binding base for named things | Semantic Resolver |
| [Variable](Variable.md) | Global/static/local data object | Semantic Resolver |
| [Parameter](Parameter.md) | A function parameter | Semantic Resolver |
| [Function](Function.md) | A function/its signature/body summary | Semantic Resolver |
| [Statement](Statement.md) | A structured statement (coverage unit) | Parser (structure) |
| [Expression](Expression.md) | An expression (decision/branch unit) | Parser (structure) |
| [CallSite](CallSite.md) | A concrete call location (builds the call graph) | Semantic Resolver |
| [Macro](Macro.md) | A preprocessor macro definition | Preprocessor |
| [Dependency](Dependency.md) | A needed external symbol/type/header | Interface Analyzer |
| [Reference](Reference.md) | A use-site of a symbol (read/write/call/addr) | Semantic Resolver |

### Test domain
| Entity | Purpose | Owner |
|---|---|---|
| [TestEnvironment](TestEnvironment.md) | The container binding a UUT to its stubs/driver/tests | Interface Analyzer |
| [Stub](Stub.md) | A generated replacement for a dependency | Stub Generator |
| [Driver](Driver.md) | The generated harness that runs a UUT | Driver Generator |
| [SkeletonTest](SkeletonTest.md) | An empty test scaffold to be filled | Skeleton Generator |
| [TestCase](TestCase.md) | A concrete test (inputs + expected outputs) | Test authoring (user/AI-accepted) |
| [TestExecution](TestExecution.md) | The result of running a TestCase on a target | Test Executor |
| [CoverageResult](CoverageResult.md) | Coverage measured for an execution | Coverage Engine |
| [Report](Report.md) | An aggregated, exportable report | Report Engine |
| [AIContext](AIContext.md) | Read-only snapshot + advice consumed/produced by AI | AI Advisor |

### Cross-cutting
| Entity | Purpose | Owner module |
|---|---|---|
| [**Diagnostic**](Diagnostic.md) **(v1.1)** | A normalized error/warning/info from **any** stage — the single home for all tool output describing a problem | Project Database (many producers; **never** the AI Advisor) |

Also: [RelationshipDiagram.md](RelationshipDiagram.md), [OwnershipMatrix.md](OwnershipMatrix.md), [VersioningStrategy.md](VersioningStrategy.md).

---

## 4. Alignment note (IDM ↔ ProjectDatabase)
The IDM is the canonical vocabulary. A few architecture-doc names are synonyms kept for continuity: `CoverageResult ≡ CoverageRecord`, `TestExecution ≡ ExecutionResult`, `SkeletonTest ≡ TestCaseSkeleton`, `CallSite` aggregates into the `CallEdge`/call-graph, `TestEnvironment` bundles `UnitUnderTest + InterfaceModel`. Where both names appear, the IDM name is authoritative.
