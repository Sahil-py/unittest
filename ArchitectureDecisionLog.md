# Architecture Decision Log

Chronological, append-only record of architecturally-significant decisions for CAN Do It. Each ADR is immutable once **Accepted**; a reversal is a **new** ADR that supersedes it.

**Status values:** `Accepted` · `Superseded by ADR-nnn` · `Deferred` · `Rejected`

---

## Index

| ADR | Title | Version | Status | Finding |
|---|---|---|---|---|
| [ADR-001](#adr-001) | Compiler knowledge = Data (Profile) + Behavior (Plugin) | 1.0 | Accepted | — |
| [ADR-002](#adr-002) | The parser knows only Tokens, AST, and the Compiler Profile | 1.0 | Accepted | — |
| [ADR-003](#adr-003) | The Project Database is the system of record; the AST is transient | 1.0 | Accepted | — |
| [ADR-004](#adr-004) | The deterministic pipeline never depends on AI | 1.0 | Accepted | — |
| [ADR-005](#adr-005) | Everything variable is a plugin, wired by DI at one composition root | 1.0 | Accepted | — |
| [ADR-006](#adr-006) | Entities are immutable after publish; mutation creates a new revision | 1.0 | Accepted | — |
| [ADR-007](#adr-007) | Freeze v1.0 and run a pre-implementation architecture review | 1.0 | Accepted | — |
| [ADR-008](#adr-008) | **Introduce the `Diagnostic` entity** | **1.1** | **Accepted** | AR-15 |
| [ADR-009](#adr-009) | **Per-translation-unit compile commands** | **1.1** | **Accepted** | AR-21 |
| [ADR-010](#adr-010) | **Record layout is a profile-selected strategy, not core code** | **1.1** | **Accepted** | AR-17 |
| [ADR-011](#adr-011) | **Mandatory Graph Traversal Contract** | **1.1** | **Accepted** | AR-08 |
| [ADR-012](#adr-012) | **Defer the remaining 20 review findings (with owners)** | **1.1** | **Accepted** | AR-01…AR-24 |

---

<a name="adr-001"></a>
## ADR-001 — Compiler knowledge = Data (Profile) + Behavior (Plugin)
**Version:** 1.0 · **Status:** Accepted *(reinforced by ADR-010)*
**Decision:** Compiler variance is expressed as **data** in the Compiler Knowledge Base (`CompilerProfiles/<Compiler>/*.json`) plus **behavior** in a compiler plugin (`IToolchainAdapter`, `ICompilerDetector`, `IEmitDialect`). No compiler name appears in the core.
**Consequences:** Supporting a new compiler = new KB data + new plugin; the core is untouched. This decision is what ADR-010 later extends to layout.

<a name="adr-002"></a>
## ADR-002 — The parser knows only Tokens, AST, and the Compiler Profile
**Version:** 1.0 · **Status:** Accepted
**Decision:** The parser contains no `if (tasking)`. Every dialect question is answered by profile data via extension-resolver hooks.
**Consequences:** One parser binary serves all compilers. *(Note: ADR-010 closed the one place where this claim was still leaking — struct layout in the Semantic Resolver.)*

<a name="adr-003"></a>
## ADR-003 — The Project Database is the system of record; the AST is transient
**Version:** 1.0 · **Status:** Accepted
**Decision:** After lowering, all downstream modules consume the neutral, persisted model — never the AST.
**Consequences:** Generators/reports/AI are parser-independent; the AST can be swapped without touching consumers.

<a name="adr-004"></a>
## ADR-004 — The deterministic pipeline never depends on AI
**Version:** 1.0 · **Status:** Accepted
**Decision:** AI is a read-only side-car. It consumes snapshots, produces non-authoritative advice, and is absent from import→build→run→coverage→report. The product is fully functional offline.
**Consequences:** Certification evidence is reproducible. *(ADR-008 reinforced this: AI may never produce a `Diagnostic`.)*

<a name="adr-005"></a>
## ADR-005 — Everything variable is a plugin, wired by DI at one composition root
**Version:** 1.0 · **Status:** Accepted
**Decision:** Compiler, launcher, coverage, exporter, AI (and future MISRA/AUTOSAR) are plugins behind L0 contracts.
**Consequences:** The core is Open/Closed. ADR-010 and ADR-011 both landed as *capabilities within this existing scheme* — no new modules were needed.

<a name="adr-006"></a>
## ADR-006 — Entities are immutable after publish; mutation creates a new revision
**Version:** 1.0 · **Status:** Accepted
**Decision:** Revision-scoped, immutable-after-publish records; history is retained.
**Consequences:** Thread-safe reads and reproducible snapshots — **but** unbounded growth with no GC policy (review finding **AR-01**, deferred in ADR-012 as the highest-priority deferred item).

<a name="adr-007"></a>
## ADR-007 — Freeze v1.0 and run a pre-implementation architecture review
**Version:** 1.0 · **Status:** Accepted
**Decision:** Freeze the KB, Architecture, and IDM; commission an independent review before any code is written.
**Consequences:** 24 findings (`ArchitectureReview.md`). Four were accepted as model amendments (ADR-008…011); 20 deferred with owners (ADR-012). **Rationale:** amendments to a frozen model are cheap before implementation and very expensive after.

---

<a name="adr-008"></a>
## ADR-008 — Introduce the `Diagnostic` entity
**Version:** 1.1 · **Status:** Accepted · **Finding:** AR-15 (Critical)

**Context.** v1.0 typed `TranslationUnit.diagnostics` and `Report.diagnostics` as `list<Ref<Diagnostic>>` — but **no `Diagnostic` entity existed**. A dangling reference that violated the universal "all `Ref<>` must resolve" rule and left every error/warning with no identity, owner, or persistence.

**Decision.** Introduce `Diagnostic` (IDM: 34 → 35 entities) as the **single home for all tool output describing a problem**, with mandatory **deterministic normalization**.

**Key sub-decisions.**
- **Many producers, neutral owner** (invariant **OI6**): the Project Database owns identity/persistence; `producedBy`/`origin` record the producer. A single owning producer would have been a fiction.
- **No module may define its own error shape.**
- **AI may never produce a `Diagnostic`** — AI output is advice (`authoritative=false`). Preserves ADR-004 *and* determinism.
- **Normalization is a validation rule, not a guideline:** strip absolute paths, timestamps, PIDs, hostnames, locale; canonicalize numbers; sort; dedupe into `occurrenceCount`. Raw output → `rawArtifact`, excluded from hashing.
- **Content-hash id** (`diag:<scope>#<stableHash>`) ⇒ the same problem re-detected yields the same id (dedupable, diffable).

**Consequences.** ✅ All `Ref<>` now resolve. ✅ Diagnostics are deterministic (removing a root cause of the D1 fragility in AR-23). ✅ Partial failure gets a home (`status=Error` + diagnostics). ⚠️ Every producer now carries a normalization obligation (enforced by lint).
**Compatibility.** Additive; MINOR. No migration.
**Alternatives rejected.** *Per-module error types* — guarantees divergence and non-determinism. *An untyped blob* — unqueryable, unanchorable to source, and the exact anti-pattern AR-15 predicted.

---

<a name="adr-009"></a>
## ADR-009 — Per-translation-unit compile commands
**Version:** 1.1 · **Status:** Accepted · **Finding:** AR-21 (High)

**Context.** v1.0's `BuildConfiguration` was **project-scoped**: one set of includes/defines. Real builds (Make, CMake, `compile_commands.json`, TASKING/Eclipse) compile the *same file* with *different* defines per target. Files would be parsed under the wrong macro environment ⇒ wrong conditional compilation ⇒ wrong symbols ⇒ wrong tests. A silent-correctness failure at pipeline stage one.

**Decision.** Add a **`CompileCommand` value object** to `BuildConfiguration`; resolve **effective** settings onto each `TranslationUnit`.

**Key sub-decisions.**
- **Value object, not entity** — a compile command has no independent identity/lifecycle; an entity would add ownership, ids, and `Ref` resolution for no query benefit.
- **Config fields become defaults, not deprecated** — this keeps the change MINOR and preserves v1.0 behavior exactly when no commands are present.
- **TU id gains an *optional* suffix** (`#<variantKey>`, omitted for `default`) — so **every v1.0 id stays byte-identical**. Changing an id scheme would have been a MAJOR break.
- **Neutrality preserved:** `CompileCommand` stores neutral defines/includes/capabilities — **never raw flag strings**. Parsing `-DX` / `--define=X` / `/D X` is the importer's/plugin's job.

**Consequences.** ✅ Faithful import of Make/CMake/`compile_commands.json`/TASKING projects — and of future formats, with **no IDM change** (the plugin parses the native format). ✅ Multi-variant builds representable (same file, N variants ⇒ N TUs). ✅ **Incremental precision improves:** `inputHash` covers *effective* settings, so changing one file's command invalidates only that TU.
**Compatibility.** Additive; MINOR. No migration.
**Alternatives rejected.** *Storing raw command strings* — would import compiler flag syntax into the IDM, destroying compiler independence. *One config per variant* — combinatorial explosion and no per-file granularity.

---

<a name="adr-010"></a>
## ADR-010 — Record layout is a profile-selected strategy, not core code
**Version:** 1.1 · **Status:** Accepted · **Finding:** AR-17 (High) · **Extends:** ADR-001, ADR-002

**Context.** v1.0 stated struct/union layout was "computed by the Semantic Resolver from `CompilerProfile.abi`". But layout **rules are algorithms, not scalar parameters**: MSVC and GCC differ on bit-field straddling and allocation units; TASKING auto-packs halfword/word (documented in the frozen KB). A single core routine parameterized by scalar ABI facts would **silently mis-lay-out structs** — a hidden compiler dependence inside the supposedly compiler-independent core, producing wrong offsets, wrong marshaled test values, and false pass/fail **on target**.

**Decision.** Split layout three ways:
| Layer | Kind | Holds |
|---|---|---|
| **CompilerProfile** | **Data** | `abi` + **`layoutRules`** (strategy id + parameters) — KB gains `layout_rules.json` |
| **Compiler Layout Rules** | **Strategy** (`ILayoutStrategy`, in the compiler plugin; built-in `StandardCLayout`) | the **algorithm** |
| **Semantic Resolver** | **Compiler-independent consumer** | calls `ComputeLayout(...)`, stores the result — **no offsets, no compiler branch** |

**Key sub-decisions.**
- **`ILayoutStrategy` is a new capability on the *existing* compiler plugin** — not a new module. This is ADR-001 applied to layout.
- **Not folded into `IEmitDialect`:** that interface is about *spelling generated code*; layout is about *computing the ABI truth of existing code*. Different concerns.
- **Strategies must be deterministic and total** (D1). **Never guess an offset:** an un-layoutable record raises a `Semantic` `Diagnostic` (`Error`); an unresolvable strategy id is a **`Fatal`** `Profile` diagnostic.
- **`StandardCLayout` is built in** ⇒ conforming compilers need no plugin work, and a profile without `layoutRules` reproduces v1.0 byte-for-byte.

**Consequences.** ✅ "The Semantic Resolver is compiler independent" becomes **true rather than aspirational**. ✅ A compiler with exotic layout ships its own strategy; the core never changes (Open/Closed). ✅ Struct offsets — the foundation of correct test-value marshaling — are now defensible for safety work. ⚠️ Each new compiler plugin owes a layout strategy (or accepts `StandardCLayout`) plus conformance tests.
**Compatibility.** **No stored field changed** — only *who computes* the layout. Additive; MINOR. No migration.
**Alternatives rejected.** *More parameters on one core algorithm* — hides the branch; the compiler dependence remains. *Hard-code TASKING's rules* — the exact defect AR-17 identified.

---

<a name="adr-011"></a>
## ADR-011 — Mandatory Graph Traversal Contract
**Version:** 1.1 · **Status:** Accepted · **Finding:** AR-08 (High)

**Context.** The IDM is **deliberately cyclic**: recursion and mutual recursion in the call graph, self-referential and mutually-recursive types, `Symbol.aliasOf` chains, mutually-including headers. v1.0 bounded only the call-graph slice. Every other consumer — report call-tree renderer, type serializer, snapshot builder, impact analysis — could infinite-loop or stack-overflow. Because `Ref<>` hides cycles inside any single record, this is easy to introduce and hard to see in review. Recursive code and linked structures are *ubiquitous* in embedded C.

**Decision.** A normative **Graph Traversal Contract** governing the six graphs (**Call ⟲, Reference ⟲, Type ⟲, Statement, Expression, Include ⟲**), binding on **every** consumer. Six rules:
**T1** visited set · **T2** explicit depth bound · **T3** **iterative, never language-recursive** · **T4** cycle is *data*, not an error · **T5** deterministic (sorted) successor order · **T6** node budget.

**Key sub-decisions.**
- **A contract, not a module** — an L0 capability (`IGraphTraversal`) injected by DI, like `SourceSpan`. **No entity, no field, no module, no schema change.**
- **Iterative, not merely cycle-guarded (T3):** a visited set stops *cycles* but not *depth*. Statement/Expression trees are acyclic yet unbounded and will overflow a recursive walker. Both had to be closed.
- **Cycles are normal C (T4):** a tool that errors on `struct node { struct node *next; }` is broken. Cycles produce `backEdge` observations; only illegal cycles (typedef alias cycles) escalate to a `Diagnostic`.
- **Truncation is reported, never silent (T2/T6):** a silently-truncated call graph ⇒ a silently-incomplete stub set ⇒ tests that pass for the wrong reason.
- **T5 serves D1:** deterministic successor order keeps traversal-derived output reproducible.

**Consequences.** ✅ Recursive/self-referential code no longer hangs or crashes generators, reports, or analysis. ✅ Traversal output is deterministic. ⚠️ Hand-rolled recursion over these graphs is now forbidden (architecture test). ⚠️ A mandatory cycle-fixture corpus joins the golden suite.
**Compatibility.** Behavioral only; **zero schema impact**. No migration.
**Alternatives rejected.** *Per-consumer ad-hoc guards* — guarantees that one consumer forgets; that consumer is the bug. *Making the model acyclic* — impossible; C is cyclic.

---

<a name="adr-012"></a>
## ADR-012 — Defer the remaining 20 review findings (with owners)
**Version:** 1.1 · **Status:** Accepted

**Context.** The review raised 24 findings. Four required **model amendments** (ADR-008…011). The other 20 are real risks but change no entity, module, or contract shape.

**Decision.** Defer them explicitly — **with an owner and a home**, not by silence:
- **Engineering Contracts** (binding, pre-implementation, no spec change): AR-05 (interning concurrency), AR-06 (DB concurrency + event ordering), AR-10 (float canonicalization), AR-16 (toolchain timeouts), AR-18 (metadata lint), AR-19 (plugin ABI + sandboxing), AR-20 (AI snapshot allow-list), AR-22 (instrumentation contract), AR-23 (determinism conformance), AR-24 (intrinsic-emulation harness).
- **Implementation/operations design:** AR-01 (retention/GC — *highest-priority deferred*), AR-02 (coverage storage), AR-03 (indexing/caching), AR-07 (frontend memory), AR-09 (perf budgets), AR-12 (artifact GC/crash safety).
- **Future version (would be MAJOR):** AR-04 (open discriminators — revisit at v2.0 with C++), AR-11 (metadata namespacing — revisit at compiler #2), AR-13 (tri-axis version matrix — revisit at ≥2 compilers/external plugins), AR-14 (id hash versioning — pin the algorithm now, formalize later).

**Rationale.** v1.1 must stay a **small, stable, implementable** amendment. Loading it with storage engines, concurrency models, and version matrices would turn a surgical fix into a redesign — precisely what the brief forbids. Several deferred items were also *partially mitigated* by the accepted four: AR-23's biggest dependency (AR-15) is fixed; AR-18's biggest real leak (layout) is fixed by AR-17; AR-03 is partially mitigated by AR-08's node budgets.

**Consequences.** ✅ v1.1 is small and shippable. ⚠️ **AR-01 (unbounded growth) and AR-10/AR-05 (determinism substrate) must be scheduled early** — they are load-bearing, and deferral is not dismissal. Tracked in `EngineeringDecisions.md §2`.

---

## Reversal policy
An **Accepted** ADR is immutable. To change a decision, append a new ADR that **supersedes** it, stating what changed, why, and its migration impact. Never edit history — the log's value is that it records what we believed *at the time*, and why.
