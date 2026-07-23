# CAN Do It — Pre-Implementation Architecture Review

**Reviewer role:** Principal Architect (LLVM / Clang / Visual Studio perspective).
**Scope:** Read-only risk review of the **frozen** artifacts: `Architecture/`, `CompilerProfiles/` (Compiler Knowledge Base), `InternalDataModel/`.
**Mandate:** Find hidden risks that could realistically affect a commercial product. **No redesign, no renames, no new architecture.** Cosmetic items ignored.

> Several findings would require *amending* the frozen model (e.g. adding a missing entity). That is precisely why they must be surfaced **now**, before implementation locks them in. This review does not perform those amendments; it flags them.

Legend — Effort: **S** ≈ ≤1 wk · **M** ≈ 1–3 wks · **L** ≈ 1–2 mo · **XL** ≈ >2 mo (design + build + migration).

---

## 1. Scalability

### AR-01 — No retention / compaction / garbage-collection policy for revisions or artifacts
- **Severity:** High
- **Description:** The IDM mandates immutable-after-publish with "mutation = new version in a new revision," "old revisions remain readable," and "never rewrites old evidence." Artifacts are content-addressed in the Artifact Store. **Nowhere** in the frozen set is a retention, compaction, pruning, or GC policy defined for either the Project Database revisions or the Artifact Store.
- **Why it is a problem:** Monotonic, unbounded growth. Every edit/build/run appends new revision-scoped copies (Types re-interned per revision, References re-recorded, coverage maps stored per execution). An embedded file-based DB and a content-addressed blob store both grow without bound.
- **Possible consequences:** Multi-GB project databases within weeks of CI use; slow queries; disk exhaustion on build agents; backup/restore becomes impractical; customer-visible "the tool gets slower over time."
- **Example scenario:** A 300-file module under nightly CI for 3 months → ~90 revisions × full interned type tables + reference sets + per-statement coverage maps + build artifacts. DB crosses 20 GB; opening the project in the IDE takes minutes.
- **Suggested RFC title:** *RFC: Revision Retention, Artifact GC, and Historical Compaction Policy*
- **Effort:** L

### AR-02 — Per-statement coverage storage (`CoverageResult.perStatement`) explodes with suite size
- **Severity:** High
- **Description:** `CoverageResult.perStatement : map<Ref<Statement>, uint>` is stored per execution (scope=Execution) and aggregated. There is no sparsity, sampling, or roll-up-only storage strategy.
- **Why it is a problem:** Coverage rows scale as *executions × statements*. Large suites (10k cases) over large units (20k statements) imply hundreds of millions of hit-count entries per revision, each keyed by a `Ref<Statement>` string id.
- **Possible consequences:** Coverage aggregation dominates run time and storage; MC-DC aggregation (already heavier) becomes intractable; report generation times out.
- **Example scenario:** A safety project runs 8k test cases against a 15k-statement subsystem; per-run maps total ~120M entries/revision; the DB write after each CI run takes longer than the tests themselves.
- **Suggested RFC title:** *RFC: Scalable Coverage Storage — Sparse Bitsets, Roll-up Tiers, and Per-Execution Compaction*
- **Effort:** L

### AR-03 — `Reference` volume and `ProjectSnapshot` construction cost are unbounded and unspecified
- **Severity:** Medium
- **Description:** `Reference` is explicitly "high-volume" (every use-site). `ProjectSnapshot` (immutable read model for AI and Reports) and `CallGraphSlice` (derived over all `CallSite`s) have no defined cost bound, index, or caching entity.
- **Why it is a problem:** Find-usages, impact analysis, snapshotting, and call-graph slicing are core interactive operations; if a snapshot is a materialized copy or the call graph is recomputed per query, latency scales with project size.
- **Possible consequences:** UI stalls on "compute interface" / "open report"; AI advisory calls become slow; impact analysis (the basis of incremental builds) becomes a bottleneck it was meant to eliminate.
- **Example scenario:** Interface Analysis on a UUT deep in a 2M-reference codebase recomputes a depth-bounded slice from scratch each invocation; each "select unit under test" click takes 5–10 s.
- **Suggested RFC title:** *RFC: Reference Indexing, Snapshot Materialization Strategy, and Call-Graph Caching*
- **Effort:** M

---

## 2. Extensibility

### AR-04 — Closed discriminator enums (AST `NodeKind`, `typeKind`, `symbolKind`) make C++ and exotic compiler types MAJOR changes
- **Severity:** High
- **Description:** `AST.md` adds C++ support by "additional `NodeKind`s"; the IDM's `typeKind`/`symbolKind` are closed discriminators. `VersioningStrategy.md` classifies adding a value to a closed discriminator as **MAJOR**. Exotic scalar types were already forced into `PrimitiveType.category` with catch-all `Other` + `laneCount`.
- **Why it is a problem:** For a product committed to 8 compilers plus eventual C++, the type/AST discriminators are the exact axis that must grow. If every new type kind or node kind is a MAJOR (breaking) schema bump, extensibility — a stated goal — is structurally throttled.
- **Possible consequences:** C++ support becomes a breaking release requiring full migration; a compiler with a genuinely novel type (e.g., a segmented pointer, a matrix/vector type) can't be represented faithfully without breaking stored projects; teams defer support or overload `metadata`, eroding the model.
- **Example scenario:** Adding TI C6000 vector types and IAR `__saddr` pointers each needs a new `typeKind`; both ship as MAJOR bumps, invalidating every customer's stored project and every plugin built against the prior contract.
- **Suggested RFC title:** *RFC: Open Discriminator Strategy — Safe "Opaque Kind" Routing for Type/Node/Symbol Enums*
- **Effort:** M (policy + one safe fallback path), XL if retrofitted after ship

---

## 3. Thread Safety

### AR-05 — Type interning is a shared-mutable hotspot during the build/populate phase (immutability only covers post-publish)
- **Severity:** High
- **Description:** "Immutable after publish" is the safety claim, but `Type` is "interned per revision," and interning is a **write** to a shared table that happens concurrently while the Parser/Semantic Resolver populate many TUs in parallel (the Workflow Engine parallelizes builds). The frozen docs specify no concurrency model for the *population* phase.
- **Why it is a problem:** The guarantee protects readers of *published* data but says nothing about the highly concurrent producer phase where interning, symbol binding, and reference recording race. The interning map is a classic contention/correctness hazard.
- **Possible consequences:** Duplicate interned types (breaks value-semantic id determinism → breaks D1), lost references, or lock contention that serializes the parallel build and negates its benefit.
- **Example scenario:** Two worker threads resolving `const char *` in different TUs simultaneously intern it; a race yields two ids `type:ptr(const:char)` and a duplicate, so two runs of the same input produce different id sets — D1 (reproducibility) fails intermittently in CI.
- **Suggested RFC title:** *RFC: Concurrency Model for the Population Phase — Interning, Symbol Binding, and Deterministic Merge*
- **Effort:** L

### AR-06 — Cross-process DB concurrency and event-bus delivery/ordering are unspecified
- **Severity:** High
- **Description:** The Project Database is "embedded, file-based." Real usage has concurrent writers (IDE open while CI runs; multiple agents on a shared/network project). The event bus carries incremental-invalidation events (`UnitParsed`, `CoverageUpdated`) but the frozen docs state no delivery guarantee, ordering, idempotency, or at-least/at-most-once semantics.
- **Why it is a problem:** Incremental correctness *depends* on invalidation events being ordered and not lost. Concurrent revision commits to an embedded store without an MVCC/locking contract risk corruption or lost updates.
- **Possible consequences:** A missed/reordered `UnitParsed` leaves a stale `InterfaceModel` → tests built against an outdated interface pass falsely; two processes committing revisions corrupt the store.
- **Example scenario:** CI commits `rev_8` while a developer's IDE commits `rev_8'`; the embedded store has no defined arbitration → one revision's References are partially overwritten; impact analysis silently skips a changed file.
- **Suggested RFC title:** *RFC: Project Database Concurrency (MVCC/Locking) and Event Bus Delivery Semantics*
- **Effort:** L

---

## 4. Memory Ownership

### AR-07 — Peak-memory blow-up for large TUs (AST + annotated copy + lowering) and no reclamation policy for interned types of retired revisions
- **Severity:** Medium
- **Description:** `AST.md` keeps the AST transient but the Semantic Resolver produces "an annotated copy (or side-table)"; lowering then writes to the DB. For a TU pulling in hundreds of SFR headers the AST is huge, and up to three representations may be live at once. Separately, interned Types are revision-scoped shared objects with no defined reclamation when a revision is retired.
- **Why it is a problem:** Embedded/desktop deployment has bounded RAM. A pathological TU (very common in AURIX/automotive: one `.c` + 300 register headers) can spike memory; retired-revision interned graphs have no owner to free them.
- **Possible consequences:** OOM on large TUs; steadily rising memory across a long IDE session as revisions accumulate interned types with no GC.
- **Example scenario:** Importing an AURIX project where each TU includes the full `Ifx*` register set; parsing 20 such TUs in parallel each with live AST + annotated copy exhausts a 4 GB agent.
- **Suggested RFC title:** *RFC: Bounded-Memory Frontend — Streaming Lowering and Interned-Graph Reclamation*
- **Effort:** M

---

## 5. Dependency Cycles

> **Module level: No significant issues found.** The forbidden-edge rules, layering, and CI architecture tests (D3/D4) are sound and enforceable.

### AR-08 — Data-model cycles have no mandated traversal-guard contract
- **Severity:** High
- **Description:** The IDM is intentionally cyclic in data: `Function → CallSite → Function` (recursion / mutual recursion), recursive `Struct`/`Type` via pointers, `Symbol.aliasOf → Symbol`, `Statement` parent/children, `Expression` operands, `Include` cycles behind guards. Only the call-graph *slice* mentions bounded depth; no general cycle-guard/visited-set contract is imposed on consumers (generators, reports, snapshot builder, AI snapshot assembly).
- **Why it is a problem:** Every consumer that walks these graphs naively (render call tree, compute closure, serialize a type, assemble a snapshot) can infinite-loop or stack-overflow. This is a pervasive, easy-to-introduce defect class precisely because Refs make the cycles invisible in any single record.
- **Possible consequences:** Crashes/hangs on recursive code (extremely common in embedded C — ISRs, state machines, linked structures); a self-referential struct serialized without a visited-set blows the stack; report generation hangs on mutual recursion.
- **Example scenario:** `struct node { struct node *next; }` plus `void a(){b();} void b(){a();}` — the Report Engine's call-tree renderer and the type serializer both recurse without a visited-set and stack-overflow on a customer's linked-list + mutually-recursive parser code.
- **Suggested RFC title:** *RFC: Mandatory Cycle-Guard Contract for Graph Traversals (Types, Call Graph, Includes, Statements)*
- **Effort:** M

---

## 6. Performance

### AR-09 — Determinism double-run and on-read up-conversion impose recurring, unbudgeted cost
- **Severity:** Medium
- **Description:** Invariant D1 is validated by "run the pipeline twice and diff hashes" (CI cost doubling for the core path). Separately, `VersioningStrategy.md` up-converts older records "on read" without persisting until next commit, so a read-heavy tool re-migrates every load.
- **Why it is a problem:** Two structural, always-on costs: CI wall-clock and every-open migration CPU. Neither has a budget or a caching/persist-migrated escape hatch defined.
- **Possible consequences:** CI pipeline time doubles for large projects (may breach SLA); opening an older large project is slow every time because migration isn't memoized.
- **Example scenario:** A customer upgrades the tool; every subsequent open of their 5 GB legacy project re-runs `migrate_1_x_to_2_0` over millions of records because nothing writes back until they edit something.
- **Suggested RFC title:** *RFC: Determinism-Check Sampling and Migration Memoization*
- **Effort:** M

---

## 7. Serialization

### AR-10 — "Canonical JSON with normalized numbers" underpins hashing/determinism but floating-point canonicalization is unspecified and fragile
- **Severity:** High
- **Description:** README §2.4 makes a record's canonical JSON content-hashable and uses it for caching and determinism. Numbers include `float`/`decimal` fields (`PrimitiveType.min/maxValue`, `TestCase` float values, coverage percentages). "Normalized numbers" is asserted but no canonical float representation (round-trip precision, NaN/Inf, -0.0, exponent form) is defined.
- **Why it is a problem:** Float canonicalization is a notorious source of hash instability across platforms/locales/runtimes. Determinism (D1) and the content-addressed compiler/artifact cache both hang on it. If two hosts serialize `3.402e38` differently, hashes diverge.
- **Possible consequences:** False cache misses (rebuild everything) or, worse, false cache *hits*; intermittent D1 failures that erode trust in the determinism guarantee that certification evidence depends on.
- **Example scenario:** A Linux CI agent and a Windows dev machine serialize `FLT_MAX` boundary hints with different shortest-round-trip output; the shared network compiler cache thrashes and the determinism test flakes only on cross-OS teams.
- **Suggested RFC title:** *RFC: Canonical Numeric & Float Serialization for Hash Stability*
- **Effort:** M

### AR-11 — `metadata: map<string, JsonValue>` on every entity has no key-namespacing or schema — collision and interop risk as compilers multiply
- **Severity:** Medium
- **Description:** The universal `metadata` bag is the escape hatch that carries profile-derived, compiler-variable facts (`{"space":"near"}`, `{"isr":{...}}`, SFR access widths). It is untyped and unnamespaced; multiple compiler plugins/providers may use the same key with different semantics.
- **Why it is a problem:** As TASKING/GCC/IAR/TI/GHS/Keil each contribute metadata, key collisions and semantic drift are inevitable, and forward-tolerant readers silently preserve whatever they don't understand — so wrong values propagate quietly.
- **Possible consequences:** A generator reads `metadata["align"]` meaning one thing for TASKING and another for IAR; silent mis-generation of stubs/drivers; cross-plugin data corruption that no schema check catches.
- **Example scenario:** Two providers both emit `metadata["section"]`; a report groups by it assuming one convention and mislabels memory placement for the other compiler.
- **Suggested RFC title:** *RFC: Namespaced, Registered Metadata Keys with Optional Schema Validation*
- **Effort:** M

---

## 8. Persistence

### AR-12 — Orphaned artifacts, mixed-version records within a project, and embedded-store limits
- **Severity:** Medium
- **Description:** Artifacts are content-addressed and referenced by the DB, but nothing defines orphan detection when revisions are retired (compounds AR-01). "Loading never mutates on-disk until next commit" means a project can hold records at several `schemaVersion`s simultaneously after partial writes, with no invariant that a committed project is single-versioned.
- **Why it is a problem:** Orphan blobs accumulate; mixed-version projects complicate every reader and migration; the embedded file store's transactional guarantees under crash/partial-write aren't specified.
- **Possible consequences:** Disk bloat from unreferenced artifacts; subtle bugs where half a project is `v1.2` and half `v1.4`; corruption on power loss mid-commit.
- **Example scenario:** A crash during a large commit leaves TUs at `v1.4` and their References at `v1.2`; the next open applies migration inconsistently and a UUT's interface is computed from mismatched records.
- **Suggested RFC title:** *RFC: Artifact Lifecycle/Orphan GC and Single-Version Commit Invariant + Crash Safety*
- **Effort:** M

---

## 9. Versioning

### AR-13 — Three independent version axes (IDM schema × Compiler-Profile/KB schema × Plugin contract) with no cross-compatibility policy
- **Severity:** High
- **Description:** `VersioningStrategy.md` defines IDM `schemaVersion` + project `revision`. The Compiler Knowledge Base has its **own** schema version. `PluginArchitecture.md` gives plugins a **contract compatibility range**. There is no policy describing which *combinations* across these three are supported/tested.
- **Why it is a problem:** The real compatibility surface is a matrix (IDM vN × KB vM × contract vK). Without an explicit supported-combination policy and test matrix, upgrades to one axis silently break another.
- **Possible consequences:** A KB schema bump that a shipped engine can't read; a plugin built against contract v1.1 that mis-reads IDM v1.4 metadata; combinatorial field-support bugs discovered only in customer environments.
- **Example scenario:** Engine `IDM 1.4` loads a partner's `IAR plugin (contract 1.1)` serving `KB schema 2.0`; each pair was tested alone, the triple never was, and struct layout facts are silently dropped.
- **Suggested RFC title:** *RFC: Tri-Axis Version Compatibility Policy and Supported-Combination Test Matrix*
- **Effort:** M

### AR-14 — Deterministic ids embed a signature-hash whose algorithm is an unversioned part of the id contract
- **Severity:** Medium
- **Description:** IDs are deterministic and content/signature-hash-derived (`sym:...#a1b2`, interned `type:...` ids). "Changing an id scheme is MAJOR," but the *hash algorithm* itself is an implicit, unversioned dependency of every id.
- **Why it is a problem:** Any change to the hashing (collision fix, library upgrade, cross-platform normalization) silently changes every id, invalidating stored projects, caches, and cross-references — a de-facto MAJOR break not currently governed as one.
- **Possible consequences:** A "harmless" hashing library update breaks incremental caches and every stored project's Refs; determinism across tool versions is lost without anyone declaring a MAJOR bump.
- **Example scenario:** Switching the id hash from a fast non-crypto hash to a collision-resistant one to fix a rare id clash re-keys the entire database; existing reports and environments dangle.
- **Suggested RFC title:** *RFC: Versioned Identifier Hashing as an Explicit Part of the ID Contract*
- **Effort:** S

---

## 10. Error Handling

### AR-15 — `Diagnostic` is referenced (`Ref<Diagnostic>`) but is **not** a defined IDM entity (dangling type; no home for errors/warnings)
- **Severity:** Critical
- **Description:** `TranslationUnit.diagnostics : list<Ref<Diagnostic>>` and `Report.diagnostics : list<Ref<Diagnostic>>` both reference a `Diagnostic` entity that **does not exist** among the 34 frozen IDM entities. The architecture repeatedly relies on "normalized diagnostics" (parser, compiler, linker) but the data model has no place to store them.
- **Why it is a problem:** Error/warning reporting is core to a commercial C testing tool (parse errors, build failures, MISRA-style findings, unresolved includes). A dangling `Ref<Diagnostic>` means the single most important cross-cutting output — diagnostics — has no defined identity, ownership, serialization, persistence, or lifecycle. It also violates the universal validation rule that all `Ref<>` must resolve.
- **Possible consequences:** Every module invents its own ad-hoc error shape; diagnostics can't be persisted, aggregated, deduplicated, traced to `SourceSpan`s, or made deterministic (needed for D1); reports can't reliably show why a build/parse failed. This is a foundational gap that will be discovered on day one of implementation.
- **Example scenario:** A TU fails to parse; the Report Engine tries to render `report.diagnostics`, but there is no `Diagnostic` entity to read — teams bolt on an untyped blob, and diagnostic timestamps/paths leak nondeterminism that breaks the determinism invariant.
- **Suggested RFC title:** *RFC: Introduce the `Diagnostic` Entity (identity, owner, SourceSpan linkage, determinism normalization)*
- **Effort:** M (requires a governed model amendment before implementation)

### AR-16 — No build/link timeout or partial-failure semantics for the deterministic pipeline
- **Severity:** Medium
- **Description:** Execution has explicit timeouts/crash capture, but the **Build Orchestrator** (invoking native toolchains via a Toolchain Adapter) has no specified timeout, hang, or partial-failure contract. Likewise undefined: what a `TestEnvironment` does when its UUT lives in a `TranslationUnit.status = Error`.
- **Why it is a problem:** Native compilers/linkers can hang (license server stall, deadlocked subprocess). Without a timeout/cancellation contract, the pipeline can stall indefinitely; partial-parse projects have undefined downstream behavior.
- **Possible consequences:** CI jobs hang on a wedged `ltc`/`iccarm`; environments built on half-parsed code produce misleading pass/fail.
- **Example scenario:** A linker blocks on a floating license; the Build Orchestrator waits forever; the whole nightly run times out at the CI level with no useful diagnostic.
- **Suggested RFC title:** *RFC: Toolchain Invocation Timeouts, Cancellation, and Partial-Failure Propagation*
- **Effort:** M

---

## 11. Compiler Independence

### AR-17 — Struct/bit-field **layout algorithm** lives in the core Semantic Resolver, but layout rules are genuinely compiler-specific
- **Severity:** High
- **Description:** `Struct.md`/`Union.md` state that offsets, padding, and packing are "computed by the Semantic Resolver from `CompilerProfile.abi` and packing pragmas (recorded as neutral facts)." The KB provides *parameters* (sizes, alignment, packing rules), but the *algorithm* that allocates bit-fields and inserts padding differs materially between compilers (e.g., MSVC vs GCC bit-field straddling and allocation unit rules; TASKING's halfword/word packing and SFR bit-field access-width behavior already documented in the KB).
- **Why it is a problem:** If the layout algorithm is a single compiler-independent routine parameterized only by scalar ABI facts, it will silently mis-lay-out structs for compilers whose *rules* (not just sizes) differ — a hidden compiler dependence inside the "compiler-independent" core, and exactly where such claims usually break.
- **Possible consequences:** Wrong struct offsets → stub/driver-constructed test values misaligned with the target → tests pass on host but the on-target layout differs, or expected/actual struct comparisons are wrong. For safety work this is a correctness-of-evidence failure.
- **Example scenario:** A struct with mixed `int:5`/`char:3` bit-fields lays out one way under GCC rules and another under MSVC/TASKING; the core resolver bakes in one rule set; on-target tests for the other compiler compare the wrong bytes and either false-pass or false-fail.
- **Suggested RFC title:** *RFC: Layout Rules as Profile-Driven Strategy (not hard-coded in the core Resolver)*
- **Effort:** L

### AR-18 — Compiler independence is enforced by a name-grep, but compiler *concepts* leak freely through `metadata` values
- **Severity:** Medium
- **Description:** The CI guard forbids compiler *names* outside `CompilerProfile`/plugins. Nothing prevents core consumers from branching on de-facto compiler-specific `metadata` values (`metadata["space"]=="near"`, `metadata["isr"]`, calling-convention tags).
- **Why it is a problem:** The guard catches strings like "tasking" but not semantic coupling to a value only one compiler emits. Independence erodes invisibly as generators grow special cases keyed on metadata.
- **Possible consequences:** The core accretes hidden per-compiler behavior that passes the name-grep, so adding a new compiler unexpectedly changes core outputs — defeating the Open/Closed goal.
- **Example scenario:** A generator adds `if (meta["callConvention"]=="stackparm") …`; it's TASKING-only in practice; when IAR is added with no such tag, the branch is silently wrong.
- **Suggested RFC title:** *RFC: Semantic Compiler-Independence Guards Beyond Name Grep (metadata-usage lint)*
- **Effort:** S

---

## 12. Plugin Isolation

### AR-19 — Contracts (L0) interface evolution breaks external plugins; concurrent native-tool invocations share process/temp/env state
- **Severity:** Medium
- **Description:** Plugins depend only on L0 Contracts and declare a compat range — but for compiled plugins, *adding a member to an L0 interface is a breaking change* for external implementers, and the frozen docs don't define an interface-evolution policy (default methods, versioned interfaces). Separately, compiler plugins spawn native toolchains; parallel builds (Workflow sharding) share working directories, temp files, and env vars (e.g., cache dirs) with no isolation contract.
- **Why it is a problem:** Third-party/partner compiler plugins are a stated future; breaking their interface each minor release is untenable. Concurrent tool runs colliding on temp/cache files cause nondeterministic build failures (threatening D1).
- **Possible consequences:** Ecosystem friction (plugins break every release); flaky parallel builds from temp-file/env collisions; cache corruption across shards.
- **Example scenario:** Two shards compile different TUs with the same TASKING cache dir and identical intermediate `cc*.src` temp names; they clobber each other; the build fails only under parallelism.
- **Suggested RFC title:** *RFC: L0 Contract Evolution Policy + Per-Invocation Toolchain Sandboxing (temp/env/cwd)*
- **Effort:** M

---

## 13. AI Isolation

> **Largely sound.** The read-only side-car, `authoritative=false`, human-in-the-loop promotion, and offline default are strong and testable (D2).

### AR-20 — The "derived data, never raw source" AI boundary is rule-enforced, not type-enforced — and some model fields *are* source text
- **Severity:** Low
- **Description:** `AIContext.inputSnapshot` must contain "only derived model data, never raw source to parse." But the model legitimately holds source-ish text: `Macro.body`, `Function.signatureText`, `Statement`/`Expression` spans, `AsmStmt` templates. The boundary is a prose rule with no type-level enforcement.
- **Why it is a problem:** A well-meaning developer can include `Macro.body` or a source excerpt in a snapshot without violating any type, quietly turning AI into a source consumer and weakening the "AI never parses C" guarantee (and raising IP/privacy exposure for hosted providers).
- **Possible consequences:** Source leakage to a hosted AI provider; the isolation invariant becomes a documentation promise rather than an enforced property.
- **Example scenario:** A "SuggestVectors" prompt builder appends `signatureText` plus surrounding `Statement` source to give the model context; customer source now leaves the air-gap boundary via the hosted provider.
- **Suggested RFC title:** *RFC: Type-Enforced AI Snapshot Surface (allow-list of derived fields; source-text redaction)*
- **Effort:** S

---

## 14. Build System Independence

### AR-21 — `BuildConfiguration` is project-scoped; real builds have **per-file** compile commands (defines/includes vary per file)
- **Severity:** High
- **Description:** `BuildConfiguration` holds project-level `includeDirs`, `defines`, and capabilities. Real embedded/automotive builds (and the `compile_commands.json` / Make/CMake world the Scanner harvests from) routinely compile the *same* file with *different* defines/includes in different targets, and per-file flag overrides are the norm.
- **Why it is a problem:** The model can only vary compilation by creating multiple TUs under different *whole-project* configs; it cannot represent per-file defines/includes within one build. Import fidelity from real build systems is therefore lossy.
- **Possible consequences:** Imported projects parse under the wrong macro environment → wrong conditional compilation → wrong symbols/types → wrong tests. This is a silent-correctness failure at the very first pipeline stage.
- **Example scenario:** `driver.c` is compiled with `-DVARIANT=A` in one target and `-DVARIANT=B` in another within the same build; the project-scoped `BuildConfiguration` can encode only one, so half the code is parsed under the wrong variant and its functions never appear as testable units.
- **Suggested RFC title:** *RFC: Per-Translation-Unit Compile Commands (compile_commands.json fidelity)*
- **Effort:** L (touches BuildConfiguration/TranslationUnit semantics — governed amendment)

### AR-22 — Source-instrumentation coverage mutates the build; interaction with the real build system's assumptions is unspecified
- **Severity:** Medium
- **Description:** For compilers without native coverage, the Coverage Engine inserts probes *before* compile. The frozen docs don't specify how instrumented source interacts with the customer's real build (incremental checksums, generated headers, `#line` fidelity, path assumptions).
- **Why it is a problem:** Rewriting source can break incremental builds, corrupt `__LINE__`/`__FILE__`-dependent code, and desync coverage maps if line directives aren't preserved.
- **Possible consequences:** Coverage mapped to wrong lines; instrumented builds that don't reproduce the real build; broken diagnostics line numbers.
- **Example scenario:** Instrumentation shifts line numbers without emitting `#line`; a subsequent compiler error points at the wrong line and coverage highlights the wrong statements.
- **Suggested RFC title:** *RFC: Source-Instrumentation Build Contract (line-directive fidelity, incremental safety)*
- **Effort:** M

---

## 15. Testability

### AR-23 — The load-bearing determinism guarantee (D1) is only as strong as float/diagnostic canonicalization and interning determinism, which are unspecified
- **Severity:** High
- **Description:** D1 (byte-identical artifacts/results on re-run) is the foundation for caching, CI gating, and certification evidence. It transitively depends on: canonical float serialization (AR-10), diagnostic normalization (AR-15 — an entity that doesn't yet exist), and deterministic interning under concurrency (AR-05). None of these is nailed down.
- **Why it is a problem:** A guarantee that everything else leans on rests on three unspecified mechanisms. If any is non-deterministic, D1 flakes, and the flakiness will be blamed on the test rather than the missing spec.
- **Possible consequences:** Intermittent determinism-test failures undermine trust in the whole approach; content-addressed caches misbehave; certification auditors reject non-reproducible evidence.
- **Example scenario:** D1 passes on the author's machine and fails 1-in-20 on the CI farm due to concurrent interning ordering + cross-OS float formatting; weeks are lost chasing "flaky tests" that are really spec gaps.
- **Suggested RFC title:** *RFC: Determinism Conformance Spec — Enumerate and Test Every Nondeterminism Source*
- **Effort:** M

### AR-24 — Host-launcher intrinsic-emulation fidelity has no conformance harness
- **Severity:** Medium
- **Description:** Host unit testing depends on an "intrinsics emulation" library standing in for compiler intrinsics (from the KB's `intrinsic_functions.json` replacement strategies). The frozen set defines the strategy but no harness proving host emulation matches on-target semantics.
- **Why it is a problem:** If the host emulation of `__min`, saturating arithmetic, packed/SIMD ops, or CRC intrinsics diverges from the target, host tests give false confidence — the core value proposition (test on host, trust on target) silently fails.
- **Possible consequences:** Green host suites, red hardware; escaped defects in saturating/fixed-point/DSP code — the hardest bugs to catch.
- **Example scenario:** The host stub for a saturating multiply wraps instead of saturating; a filter passes on host and overflows on the TriCore; the divergence ships.
- **Suggested RFC title:** *RFC: Intrinsic Emulation Conformance Harness (host vs simulator/hardware differential testing)*
- **Effort:** M

---

## Priority Ranking (by implementation priority)

Ordering blends severity, whether it blocks/undermines a load-bearing guarantee, and whether it requires a **frozen-model amendment** best done before implementation. "Amendment" flags items that change the frozen IDM/architecture and therefore must be decided first.

| Rank | ID | Area | Severity | Amendment? | Effort | One-line risk |
|---|---|---|---|---|---|---|
| 1 | **AR-15** | Error Handling | **Critical** | **Yes** | M | `Diagnostic` referenced but not defined — errors have no home; breaks Ref-resolution + determinism. |
| 2 | **AR-21** | Build-System Indep. | High | **Yes** | L | Project-scoped build config can't represent per-file compile commands → wrong parse at stage one. |
| 3 | **AR-17** | Compiler Indep. | High | Partial | L | Struct/bit-field layout algorithm in core is really compiler-specific → wrong offsets. |
| 4 | **AR-05** | Thread Safety | High | No | L | Type interning races during parallel populate → duplicate ids → D1 breaks. |
| 5 | **AR-10** | Serialization | High | No | M | Unspecified float canonicalization → hash instability → cache + determinism fail. |
| 6 | **AR-23** | Testability | High | No | M | D1 (the keystone guarantee) rests on AR-05/AR-10/AR-15 being solved. |
| 7 | **AR-08** | Dependency Cycles | High | No | M | No mandated cycle-guard → crashes/hangs on recursive code & types. |
| 8 | **AR-06** | Thread Safety | High | No | L | No cross-process DB concurrency / event-ordering contract → corruption & stale interfaces. |
| 9 | **AR-01** | Scalability/Persist. | High | No | L | No retention/GC → unbounded DB & artifact growth. |
| 10 | **AR-13** | Versioning | High | No | M | Tri-axis version matrix (IDM×KB×plugin) with no compatibility policy. |
| 11 | **AR-02** | Scalability | High | No | L | Per-statement coverage storage explodes with suite size. |
| 12 | **AR-04** | Extensibility | High | Partial | M | Closed discriminators make C++/exotic types MAJOR breaks. |
| 13 | **AR-16** | Error Handling | Medium | No | M | No build/link timeout or partial-failure semantics → hangs. |
| 14 | **AR-24** | Testability | Medium | No | M | No host-vs-target intrinsic-emulation conformance → false host passes. |
| 15 | **AR-22** | Build-System Indep. | Medium | No | M | Source-instrumentation build interaction unspecified → wrong coverage lines. |
| 16 | **AR-11** | Serialization | Medium | No | M | Un-namespaced `metadata` keys → cross-compiler collisions. |
| 17 | **AR-19** | Plugin Isolation | Medium | No | M | L0 interface evolution breaks external plugins; tool temp/env collisions. |
| 18 | **AR-12** | Persistence | Medium | No | M | Orphan artifacts + mixed-version records + crash safety. |
| 19 | **AR-07** | Memory Ownership | Medium | No | M | Large-TU memory spike; interned graphs never reclaimed. |
| 20 | **AR-03** | Scalability | Medium | No | M | Reference volume / snapshot / call-graph cost unbudgeted. |
| 21 | **AR-18** | Compiler Indep. | Medium | No | S | Name-grep misses concept leakage via `metadata`. |
| 22 | **AR-09** | Performance | Medium | No | M | Determinism double-run + on-read re-migration recurring cost. |
| 23 | **AR-14** | Versioning | Medium | No | S | Id hash algorithm is an unversioned part of the id contract. |
| 24 | **AR-20** | AI Isolation | Low | No | S | AI snapshot "no raw source" is prose-enforced; some fields are source text. |

### Recommended gating before implementation starts
- **Resolve now (require a governed amendment):** AR-15, AR-21, and the strategy decision in AR-17 and AR-04. These change the frozen model's shape and are expensive to retrofit.
- **Pin the determinism substrate next:** AR-05, AR-10, AR-23, AR-06 — everything downstream (caching, CI gating, certification) depends on them.
- **Then the operational-longevity set:** AR-01, AR-02, AR-13.

### Areas with no significant issues
- **Dependency Cycles (module level):** No significant issues found — the forbidden-edge model and architecture tests are sound. (Data-level cycles are AR-08.)
- **AI Isolation (architecture):** No significant issues found beyond the single boundary-enforcement caveat AR-20; the read-only, optional, human-in-the-loop design is strong.
