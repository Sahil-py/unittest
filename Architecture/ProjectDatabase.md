# Project Database

> **Version:** 1.1
> **Modified because:** Accepted Findings **AR-15 — Diagnostic Entity**, **AR-21 — Per-TU Build Configuration**, **AR-08 — Graph Traversal Contract**
> **Reason:** (AR-15) `Diagnostic` was referenced but never defined — errors/warnings had no home. (AR-21) `BuildConfiguration` was project-scoped only and could not represent per-file compile commands. (AR-08) The DB walks the reference/include graphs for impact analysis and must use the shared traversal contract.
> **Backward Compatibility:** **Additive.** One new entity (`Diagnostic`), one new value object (`CompileCommand`, embedded in `BuildConfiguration` — **not** a new entity). No existing entity loses a field or changes cardinality. **MINOR** bump (1.0 → 1.1).
> **Migration Notes:** See [MigrationNotes.md](../MigrationNotes.md).

The **canonical system of record**. After lowering, everything the product needs lives here as a compiler-neutral, queryable, versioned model. It is the **data plane** between L3 stages (`ModuleDependency.md §5`).

---

## 1. Responsibilities & non-responsibilities

**Owns / does:** persist the semantic model (symbols/types), project structure, build configuration, test cases, results, coverage, and reports metadata; provide query & incremental-invalidation surfaces; version snapshots for reproducibility.

**Does NOT:** parse, know any compiler, run tools, or call AI. It is compiler-agnostic and deterministic. It stores the *lowered* model — never live AST nodes.

---

## 2. Storage strategy

- **Embedded, file-based, transactional** store per project (e.g. an embedded relational/document engine) so a project is portable and diff-able; no server required (works offline).
- **Content-addressed artifacts** live in the Artifact Store; the DB holds their `ArtifactRef` hashes.
- **Snapshots/versioning:** each import/build/run produces a `Revision`; entities are revision-scoped so historical runs and reports remain reproducible (Invariant D1).
- **Read models/DTOs** cross module boundaries; internal storage entities never leak.

---

## 3. Entity model (logical schema)

```
Project 1───* SourceFile 1───* TranslationUnit
Project 1───* BuildConfiguration ───1 ProfileRef (→ Compiler/Version/Target)
BuildConfiguration 1───* CompileCommand (value object)   [v1.1, AR-21]
CompileCommand 1───1 TranslationUnit  (per-file defines/includes; same file + variantKey ⇒ distinct TU)
Project 1───* Symbol   (base type for the semantic model)
Diagnostic *───1 {TranslationUnit | SourceFile | Function | UnitUnderTest |
                  ExecutionResult | BuildConfiguration | Project}      [v1.1, AR-15]

Symbol ◄── Function | GlobalVariable | TypeDef | Struct | Union | Enum | Macro | Parameter | Field | EnumConstant

Function 1───* Parameter,  Function 1───1 ReturnType(TypeRef)
Struct/Union 1───* Field,  Enum 1───* EnumConstant
Symbol *───* Reference (use-site: file+span, kind: read/write/call/address-of)
Function *───* CallEdge (caller→callee)  ⇒  CallGraph
Symbol 1───* Dependency (needs: type X, symbol Y, header Z)

UnitUnderTest 1───1 InterfaceModel 1───* StubbableDependency
UnitUnderTest 1───* TestCase 1───* TestVector(inputs, expected)
TestCase 1───* ExecutionResult (per run/revision)
ExecutionResult 1───1 CoverageRecord
Project 1───* Report ───* ReportArtifactRef

Artifact (ref+hash) ◄── StubArtifact | DriverArtifact | SkeletonArtifact | BuildArtifact | ReportArtifact
```

### Entity catalog

| Entity | Key fields | Owned by | Notes |
|---|---|---|---|
| `Project` | id, name, roots, revision | DB | top aggregate |
| `SourceFile` | path, contentHash, kind, includeOf[] | DB | drives incremental invalidation |
| `TranslationUnit` | rootFile, includeClosure[], profileRef, **variantKey, compileCommandRef, effectiveDefines, effectiveIncludeDirs** | DB | parse unit. **(v1.1)** effective settings are *resolved* per TU; `(rootFile, config, variantKey)` is unique |
| `BuildConfiguration` | includeDirs, defines, capabilities, profileRef, **compileCommands[], resolutionPolicy** | DB (from Scanner/Detector) | intent, not raw flags. **(v1.1)** config fields are **defaults**; `compileCommands` override per file |
| `CompileCommand` *(value object, v1.1)* | file, variantKey, includeDirs?, defines?, capabilityOverrides?, workingDirectory?, excluded, originHash | DB (embedded in BuildConfiguration) | **neutral** per-file compile intent parsed from Make/CMake/`compile_commands.json`/TASKING projects — **never a raw flag string** |
| `Diagnostic` *(v1.1)* | severity, category, origin, code, nativeCode?, message, primarySpan?, scopeRef, occurrenceCount, rawArtifact? | DB (many producers) | **normalized** error/warning/info. Deterministic: absolute paths, timestamps, PIDs, locale stripped; sorted; deduped. **AI never produces one.** |
| `Function` | name, signature, storage, qualifiersMeta, span, isEntryCandidate | DB (lowered from AST) | ISR/attr facts in metadata |
| `Parameter` | name, typeRef, index, direction(in/out/inout) | DB | direction inferred (pointer/const) |
| `GlobalVariable` | name, typeRef, storage, placementMeta, span | DB | test input/output surface |
| `TypeDef/Struct/Union/Enum` | name, members, size, align, packing | DB | sizes from `Abi` at resolve time |
| `Field` | name, typeRef, bitWidth?, offset | DB | layout from Profile ABI |
| `Macro` | name, params?, body, isFunctionLike | DB | from preprocessor trace |
| `Reference` | symbolId, file, span, useKind | DB | powers "find usages", impact analysis |
| `CallEdge` | callerId, calleeId, callSiteSpan, isIndirect | DB | the call graph |
| `Dependency` | fromSymbol, toSymbol/type/header, kind | DB | feeds Interface Analysis |
| `UnitUnderTest` | functionId(s), scope | DB | user- or auto-selected |
| `InterfaceModel` | uutId, params, globalsIn/Out, stubbables[], callGraphSlice | Interface Analyzer→DB | see `InterfaceAnalysis.md` |
| `StubbableDependency` | symbolId, reason(external/library/intrinsic), suggestedStub | Interface Analyzer→DB | |
| `TestCase` | uutId, name, vectors[], author(user/ai/import) | DB | AI-authored flagged, never authoritative |
| `TestVector` | inputs(map), expected(map), boundaries | DB | |
| `ExecutionResult` | testCaseId, revision, status, actuals, logsRef, targetKind | Test Executor→DB | |
| `CoverageRecord` | executionId, statement%, branch%, mcdc%, mapRef | Coverage→DB | |
| `Report` | id, scope, generatedAt, artifactRefs[] | Report Engine→DB | |
| `Artifact` | ref(hash), kind, producer, revision | Artifact Store (DB holds ref) | content-addressed |
| `AdviceRecord` | targetId, kind, payload, provider, accepted? | AI Advisor→DB | **non-authoritative**, clearly tagged |

---

## 4. Relationships that matter most

- **File → TU → Symbol → Reference → CallEdge:** the *impact graph* used for incremental rebuilds and "find usages".
- **UnitUnderTest → InterfaceModel → StubbableDependency:** drives stub/driver generation.
- **TestCase → ExecutionResult → CoverageRecord → Report:** the *evidence chain* for a report; every report row traces to a run and a revision.
- **BuildConfiguration → ProfileRef:** ties the whole project to a specific compiler profile version (reproducibility).
- **AdviceRecord → any target:** AI outputs hang *off* the model, never inside authoritative entities.

---

## 5. Public API (L0)

```csharp
interface IProjectDatabase {
    IRevision BeginRevision(string reason);              // unit of work / snapshot
    // Writers (used by lowering, analyzers, generators, executor, coverage, report)
    void Upsert<T>(T entity) where T : IEntity;
    void RecordReferences(IEnumerable<Reference> refs);
    void RecordCallEdges(IEnumerable<CallEdge> edges);
    // Readers (read models / DTOs only — never internal entities)
    IQuery<TDto> Query<TDto>();                            // typed, compiler-neutral projections
    Symbol? FindSymbol(SymbolId id);
    CallGraphSlice CallGraphOf(SymbolId root, int depth);
    ImpactSet ImpactOf(FileId changed);                   // incremental invalidation
    IReadOnlyList<UnitUnderTest> TestableUnits(Filter f);
    ProjectSnapshot Snapshot(RevisionId r);               // immutable read snapshot (AI, reports)
    void Commit(IRevision r); void Rollback(IRevision r);
}
```

- **AI and Report Engine receive only `ProjectSnapshot`** (immutable, read-only) — they cannot mutate the model.
- Writers are transactional and revision-scoped; a failed stage rolls back cleanly.

---

## 6. Incremental invalidation (how re-runs stay cheap & correct)

Every entity records its **inputs' hashes** (source content, profile version, options). On change, `ImpactOf(file)` walks File→TU→Symbol→Interface→Artifact→Build→Run→Coverage→Report and marks the minimal dirty set. Only dirty stages re-execute. This is what makes large-project edit-build-test loops fast **and** deterministic.

**(v1.1, AR-08)** `ImpactOf` traverses the **Reference graph** and the **Include graph**, both of which can contain cycles (alias chains; mutually-including headers). It **must** use the shared traversal service — visited set, explicit depth/node bounds, iterative walk, deterministic successor order — per [GraphTraversalContract.md](GraphTraversalContract.md). A truncated impact walk must report its outcome rather than silently under-invalidating (which would produce stale, falsely-passing tests).

**(v1.1, AR-21)** A TU's `inputHash` covers its **effective** defines/includes (resolved from config defaults ⊕ its `CompileCommand`), plus `CompileCommand.originHash`. Consequence: changing one file's compile command invalidates **only that TU**, not the whole project — per-file variance is now both representable *and* incrementally precise.

---

## 7. Invariants
- **DB1** Compiler-agnostic: no compiler-specific columns; compiler facts are neutral values (sizes, names, metadata) already resolved via the Profile.
- **DB2** No AST inside the DB (optional serialized blob in Artifact Store only).
- **DB3** AI writes only `AdviceRecord`s, always tagged non-authoritative.
- **DB4** Every result/report is revision-pinned to a `ProfileRef` + source hashes ⇒ reproducible.
