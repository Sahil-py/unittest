# Contract: IProjectKnowledgeModel

| | |
|---|---|
| **Architecture module** | Project Database (**unchanged**) — the **system of record** |
| **Layer** | L3 (data plane between all L3 stages) |
| **Binds to** | Architecture v1.1 `ProjectDatabase.md`, `ModuleDependency.md §5`; IDM v1.1 (all 35 entities) |
| **Key ADRs** | **ADR-003** (system of record), **ADR-006** (immutable after publish), ADR-008 (owns `Diagnostic` persistence), ADR-011 (traversal) |

---

## 1. Purpose
The **canonical, compiler-neutral, versioned system of record**. Everything the product knows lives here after lowering. It is the **data plane** through which L3 modules communicate — peers never call each other, they meet here (`ModuleDependency.md §5`). It also answers the question that makes incremental builds possible: *what is affected by this change?*

## 2. Responsibilities
- **Persist and serve** every IDM entity, revision-scoped.
- Enforce **immutability after publish** (ADR-006): a write produces a new version in a new revision; published records are never mutated in place.
- Provide **atomic revision commit** — a revision is visible all-at-once or not at all.
- Provide **query/read-model** surfaces: by id, by kind, by file, by symbol; plus `ProjectSnapshot` (an immutable read view).
- Provide **`ImpactOf`** — the incremental invalidation walk (File → TU → Symbol → Interface → Artifact → Build → Run → Coverage → Report) that computes the **minimal dirty set**.
- **Intern** `Type` records (value-semantic dedup) within a revision.
- Own `Diagnostic` **persistence and identity** (invariant **OI6**) — see `IDiagnosticService`.
- Validate on write: all `Ref<>` resolve; ids unique; entity-specific validation rules from the IDM.

## 3. Non-Responsibilities
- **Does not compute** anything semantic: no parsing, no layout, no interface analysis, no coverage math. It **stores and serves**.
- **Does not store the AST** (ADR-003) — the AST is transient and must not escape L2.
- **Does not store artifact bytes** — those live in the Artifact Store; the DB holds `ArtifactRef` hashes.
- **Does not decide** what is dirty *semantically* — it walks the recorded dependency edges.
- **Does not interpret** `metadata` values (they are opaque to it).

## 4. Consumes
| Entity | From |
|---|---|
| **All 35 IDM entities** | Written by their respective owners (see `OwnershipMatrix.md`) |
| `RevisionId` | The Workflow Engine's unit of work |

## 5. Produces
| Entity | Notes |
|---|---|
| *(persistence + read models for all entities)* | It **owns `Project`** (the root aggregate) and **`Diagnostic`** persistence/identity |
| `ProjectSnapshot` | An immutable read view (not a new entity — a view over a revision) |
| `Diagnostic` | Category `Internal` (validation failures) |

## 6. Public Operations

### `BeginRevision` / `Commit` / `Abort`
- **Purpose:** Transactional unit of change (ADR-006).
- **Inputs:** `BeginRevision(projectRef, baseRevision)` → `RevisionId`; `Commit(revisionId)`; `Abort(revisionId)`
- **Outputs:** `CommitResult { revision, published: count, diagnostics[] }`
- **Errors:** `ValidationFailed` (Error — commit rejected), `ConcurrentCommit` (Error), `CommitFailed` (Fatal)
- **Preconditions:** Revision open; all staged records pass IDM validation.
- **Postconditions:** **Atomic**: every record in the revision becomes visible together, or none does. After commit the revision is **immutable**. `Abort` leaves **no** partial state.

### `Upsert<T>` / `UpsertBatch<T>`
- **Purpose:** Stage an entity into the open revision.
- **Inputs:** `entity: T` (T = any IDM entity), `revisionId`
- **Outputs:** `EntityId`
- **Errors:** `UnresolvedRef` (Error), `DuplicateId` (Error), `ValidationRuleViolated` (Error), `ImmutableRecord` (Error — attempted mutation of a published record)
- **Preconditions:** Revision open; the caller **owns** this entity kind (`OwnershipMatrix.md` OI1/OI6).
- **Postconditions:** Staged, not yet visible. `Type` records are **interned** (structurally-identical types collapse to one id).

### `Get<T>` / `Query<T>`
- **Purpose:** Read entities from a revision.
- **Inputs:** `Get(EntityId, revisionId)`; `Query(spec, revisionId)` (by kind, file, symbol, scope…)
- **Outputs:** `T` / `T[]` — **deterministically ordered**
- **Errors:** `NotFound`, `RevisionNotFound`
- **Preconditions:** Revision exists.
- **Postconditions:** **Read-only, snapshot-consistent** — readers never observe a torn/partial revision.

### `Snapshot`
- **Purpose:** An immutable read view of a whole revision (used by Reports and — read-only — by AI).
- **Inputs:** `SnapshotRequest { projectRef, revisionId, scope? }`
- **Outputs:** `ProjectSnapshot` (immutable)
- **Errors:** `RevisionNotFound`
- **Postconditions:** Safe to share across threads/processes; **never** exposes mutable internals.

### `ImpactOf`
- **Purpose:** Compute the **minimal dirty set** for a change (the basis of incremental builds).
- **Inputs:** `ImpactRequest { changed: Ref<File>[] | configChanged | profileChanged, revisionId, maxDepth, maxNodes }`
- **Outputs:** `ImpactResult { dirty: EntityId[], outcome: TraversalResult.outcome }`
- **Errors:** `TraversalTruncated` (Warning — **must be surfaced**, never silently under-invalidated)
- **Preconditions:** Dependency edges recorded (includes, references, TU input hashes).
- **Postconditions:** **Walks the Reference and Include graphs via `IGraphTraversal`** (ADR-011) — both can contain cycles. A truncated walk is **reported**; under-invalidation would produce stale, falsely-passing tests, so truncation must never be silent.

### `Intern<Type>`
- **Purpose:** Deduplicate structurally-identical types within a revision.
- **Inputs:** `Type` (structural form)
- **Outputs:** `Ref<Type>` (canonical id)
- **Errors:** `InternFailed`
- **Postconditions:** **Deterministic**: the same structural type always yields the same id (D1). *(Concurrency of interning is **deferred AR-05** — see §9.)*

## 7. Dependencies
- Storage engine (embedded; **the IDM is storage-independent** — do not leak the engine into the model)
- Artifact Store (for `ArtifactRef` resolution)
- **`IGraphTraversal`** (for `ImpactOf` — ADR-011)
- `IDiagnosticService` (validation diagnostics)

## 8. Forbidden Dependencies
`IProjectScanner` · `ILexer` · `IParser` · `ISemanticResolver` · `IInterfaceAnalyzer` · Generators · `ITestRunner` · `ICoverageProvider` · `IReportGenerator` · `ICompilerAdapter` · **`IAIProvider`** · `ICompilerProfileManager`.
**The DB depends on no producer.** Producers depend on *it*. It must never call back into a pipeline module — that would invert the data plane and create a cycle.
**It must never see the AST** (ADR-003) or a `CompilerProfile`.

## 9. Thread Safety Requirements
- **Concurrent readers + concurrent stagers are the normal case** (parallel TU processing).
- Reads are **snapshot-consistent and lock-free**; a reader never observes a partially-committed revision.
- Commit is **atomic and serialized** per project.
- ⚠️ **Known deferred risks — do not improvise:**
  - **AR-05** (interning races during parallel populate) → *Population-Phase Concurrency Contract*.
  - **AR-06** (cross-process concurrency; event ordering) → *Storage Concurrency & Event Delivery Contract*.
  If your implementation is blocked on either, **escalate** (`README.md §6`). A local ad-hoc lock becomes the de-facto architecture.

## 10. Determinism Requirements
- All query/traversal results are **deterministically ordered** (by `EntityId`) — never hash-map or thread-completion order (D1).
- **Interning is deterministic**: identical structural types ⇒ identical ids across runs and machines.
- Entity ids are content/signature-derived and **stable across re-import of unchanged source**.
- ⚠️ Persisted numbers must use the canonical numeric form (**AR-10 float canonicalization is deferred** — pin it before relying on content hashes).

## 11. Diagnostics Produced
| Code | Severity | Category | When |
|---|---|---|---|
| `CDI-DB-0001` | Error | Internal | A `Ref<>` does not resolve within the revision |
| `CDI-DB-0002` | Error | Internal | Duplicate `EntityId` |
| `CDI-DB-0003` | Error | Internal | IDM validation rule violated |
| `CDI-DB-0004` | Error | Internal | Attempt to mutate a published record (ADR-006) |
| `CDI-DB-0005` | Error | Internal | Ownership violation: a module wrote an entity it does not own (OI1) |
| `CDI-DB-0006` | Warning | Internal | `ImpactOf` traversal truncated (depth/node budget) |
| `CDI-DB-0007` | Fatal | Internal | Commit failed / store corruption |
| `CDI-DB-0008` | Error | Internal | Concurrent commit conflict |

## 12. Performance Expectations
- `Get` by id: **O(1)**; `Query` by an indexed key (file, symbol, kind): sub-linear — indexes are required, not optional.
- Commit: proportional to **staged** records, not total project size.
- `ImpactOf`: proportional to the **impacted** subgraph, not the whole project — that is its entire purpose.
- `Snapshot`: must **not** deep-copy the project (view over the revision).
- ⚠️ **Deferred scale risks:** AR-01 (no retention/GC ⇒ unbounded growth — *highest-priority deferred item*), AR-02 (per-statement coverage volume), AR-03 (`Reference` volume, snapshot/call-graph cost). Design indexes with these in mind; **do not invent a retention policy** — escalate.

## 13. Definition of Done
- Acceptance Criteria pass.
- **Atomicity test:** kill the process mid-commit ⇒ the revision is absent, never half-applied.
- **Immutability test:** any attempt to mutate a published record is rejected (`CDI-DB-0004`).
- **Determinism test:** two identical imports ⇒ byte-identical entity sets and ids (D1).
- **Cycle test:** `ImpactOf` terminates on mutually-including headers and alias cycles, via `IGraphTraversal`.
- **Ownership test:** a module writing an entity it does not own is rejected (`CDI-DB-0005`).
- **No AST, no `CompilerProfile`** reachable from the DB (architecture test).

---

## Data Ownership Statement
| | |
|---|---|
| **Consumes** | All IDM entities (from their owners); `RevisionId` |
| **Produces** | Persistence + read models for all entities; **owns `Project`** and **`Diagnostic` persistence/identity (OI6)**; `ProjectSnapshot` views |
| **Never Modifies** | The *semantics* of any entity — it stores what owners give it. Never rewrites a published record. |
| **Never Owns** | `CompilerProfile` (Profile Provider); the AST (transient, L2); artifact **bytes** (Artifact Store); the *authorship* of `Symbol`/`Type`/`Function`/etc. (Semantic Resolver) |
| **Never Depends On** | Any producer module; the AST; `CompilerProfile`; **AI** |

## Acceptance Criteria
- ✓ Persists and serves all 35 IDM entities, revision-scoped
- ✓ **Atomic** revision commit — all-or-nothing
- ✓ **Immutable after publish**; mutation attempts rejected (ADR-006)
- ✓ All `Ref<>` resolve on commit; ids unique; IDM validation enforced
- ✓ Enforces ownership (OI1/OI6): a module cannot write an entity it does not own
- ✓ Interns `Type` deterministically
- ✓ `ImpactOf` computes the **minimal** dirty set and **terminates on cyclic graphs** via `IGraphTraversal`
- ✓ Truncated impact walks are **reported**, never silently under-invalidated
- ✓ Snapshot-consistent, lock-free reads; no torn revisions
- ✓ Never stores the AST or a `CompilerProfile`
- ✓ Deterministic ordering everywhere · Thread safe

## Failure Scenarios
| Scenario | Expected behaviour | Diagnostics | Recovery |
|---|---|---|---|
| Unresolved `Ref<>` on commit | **Reject the commit** | `CDI-DB-0001` | Producer fixes the record; nothing partial is published |
| Module writes an entity it does not own | Reject | `CDI-DB-0005` | Architecture violation — fix the caller |
| Mutation of a published record | Reject | `CDI-DB-0004` | Producer must create a new revision (ADR-006) |
| **Circular include** during `ImpactOf` | Terminate via visited set; record a back-edge | — (normal) | Cycles are **data, not errors** (ADR-011) |
| Impact walk exceeds budget | Return `DepthLimitExceeded`/`NodeBudgetExceeded` and **surface it** | `CDI-DB-0006` | Caller must **not** treat a partial dirty set as complete — conservatively rebuild or escalate |
| Crash mid-commit | Revision absent on restart | `CDI-DB-0007` if store is damaged | Re-run the stage; no corruption |
| Concurrent commits (IDE + CI) | One wins; the other is told to rebase | `CDI-DB-0008` | ⚠️ Full policy is **deferred AR-06** — escalate, do not invent MVCC |
| Store grows without bound | *(Known)* | — | ⚠️ **Deferred AR-01** — no retention policy exists yet. Escalate. |

## Future Extension Points
- **Storage engine is replaceable** — the IDM is storage-independent by design (embedded → columnar/server) with **no contract change**.
- **New entity** (a future MISRA finding, a requirement link): additive; register its owner in `OwnershipMatrix.md`.
- **New index / read model** (e.g. a materialized call-graph cache for AR-03): purely internal; no contract change.
- **Retention/compaction (AR-01)** and **coverage tiering (AR-02)** plug in behind the existing persistence surface when their RFCs land.

## References
- **Architecture:** `ProjectDatabase.md` (entity catalog, logical schema, `ImpactOf`), `ModuleDependency.md §5` (the DB is the L3 data plane), `GraphTraversalContract.md` (ADR-011), `AST.md` (AST is transient — never persisted).
- **IDM entities:** **all 35** — see `InternalDataModel/README.md §3`; ownership per `OwnershipMatrix.md` (**OI1**, **OI6**).
- **Compiler Profile elements:** **none.** The DB never reads a profile — this is what keeps the system of record compiler-neutral.
- **Engineering Decisions:** D-04 (`Diagnostic` many-producer/neutral owner), §2 deferred: AR-01, AR-02, AR-03, AR-05, AR-06, AR-10, AR-12.
- **ADR:** **ADR-003**, **ADR-006**, ADR-008, ADR-011, ADR-012.
