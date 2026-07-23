# Acceptance Criteria — Consolidated

Every module's acceptance criteria in one place, plus the **system-wide criteria** that no single module owns but that the product lives or dies by.

A module is **not done** until *its* box is fully ticked **and** it satisfies the seven laws (`README.md §3`).

---

## Part A — System-wide criteria (the ones that matter most)

These are cross-cutting. They are the executable proof that the architecture is real rather than aspirational.

### A1 — Determinism (invariant **D1**)
- ✓ Run the full pipeline **twice** on identical inputs ⇒ **byte-identical** artifacts, verdicts, coverage numbers, diagnostics, and reports.
- ✓ Holds across **OSes**, **locales** (test a Turkish locale — the classic case-folding trap), and **thread counts**.
- ✓ No timestamps, absolute paths, PIDs, hostnames, or hash-map ordering in any persisted data or generated source.
- ✓ Every collection is **sorted deterministically**.
- ⚠️ Depends on: diagnostic normalization (done — ADR-008), deterministic interning (**AR-05**, deferred), float canonicalization (**AR-10**, deferred). **Escalate; do not improvise.**

### A2 — AI-optionality (invariant **D2**)
- ✓ **Uninstall the AI plugin ⇒ import, parse, analyze, generate, build, run, cover, and report ALL still work.**
- ✓ Running with AI **enabled** vs **disabled** produces **byte-identical** artifacts, verdicts, coverage numbers, and report figures.
- ✓ **No deterministic module imports `IAIProvider`** (architecture test).
- ✓ AI produces **no `Diagnostic`** (rejected by `IDiagnosticService`).
- ✓ The product is fully functional **offline / air-gapped**.

### A3 — Compiler independence (**ADR-001/002/010**)
- ✓ **No compiler name** appears in any core module (only in `CompilerProfile`, KB data, and plugins).
- ✓ **No raw compiler flag** appears in any IDM field (only inside the adapters).
- ✓ The **parser** contains no hard-coded extension keyword, pragma, attribute, or intrinsic.
- ✓ The **Semantic Resolver** contains **no layout arithmetic** — all offsets come from an `ILayoutStrategy`.
- ✓ **`IReportGenerator` does not depend on `CompilerProfile`.**
- ✓ 🎯 **The real proof (M8): adding GCC = a new plugin + new KB data, with ZERO core change.**

### A4 — Graph safety (**ADR-011**)
- ✓ **No hand-rolled recursion** over the six graphs (Call, Reference, Type, Statement, Expression, Include).
- ✓ The **mandatory cycle-fixture corpus** passes for every graph consumer: direct recursion, mutual recursion, self-referential struct, mutually-recursive structs, typedef cycle (**must error**), mutually-including headers.
- ✓ Deeply-nested code does **not** stack-overflow (iterative walks — T3).
- ✓ Truncation is **always reported**, never silent.

### A5 — One error shape (**ADR-008**)
- ✓ **No module defines its own error/warning type.** `Diagnostic` is the only one.
- ✓ All `Ref<Diagnostic>` resolve (the v1.0 dangling-reference defect is gone).
- ✓ Every persisted `message` is free of absolute paths, timestamps, PIDs, hostnames, addresses, and locale text.
- ✓ Identical diagnostics deduplicate into `occurrenceCount` (race-free).

### A6 — Immutability & reproducibility (**ADR-006**)
- ✓ Published records are **never** mutated; a change creates a new revision.
- ✓ A revision commit is **atomic** — kill the process mid-commit ⇒ the revision is absent, never half-applied.
- ✓ `TestExecution` history is **never rewritten** (re-run ⇒ a new record) — this is what makes trends and certification evidence trustworthy.
- ✓ Toolchain + plugin versions are **recorded in the revision**.

### A7 — The end-to-end criterion
- ✓ 🎯 **A real TASKING project imports, a UUT is selected, stubs + driver are generated, it builds, runs on the host, produces a correct verdict, measures coverage, and renders a report — with no human intervention beyond selecting the UUT.**

---

## Part B — Per-module criteria

*(Each module's full list lives in its contract; this is the consolidated checklist.)*

### `IProjectScanner`
✓ Finds all TUs · ✓ Finds all headers · ✓ Finds build files · ✓ Produces `BuildConfiguration` **with per-file `CompileCommand`s** · ✓ Same file + 2 variants ⇒ 2 commands · ✓ **Neutral defines/includes — no raw flags** · ✓ Produces `Diagnostic`s · ✓ **Never modifies project files** · ✓ Deterministic · ✓ Thread safe · ✓ Incremental

### `ICompilerDetector`
✓ Detects from evidence · ✓ **No compiler name in the module** (signals are plugin data) · ✓ Deterministic tie-break · ✓ **Reports ambiguity instead of guessing** · ✓ Supports + records user override · ✓ Pins a **validated** profile · ✓ Never compiles on the fast path

### `ICompilerProfileManager`
✓ Loads + validates the KB · ✓ **Refuses to serve an invalid profile** · ✓ Resolves `layoutRules.strategy`; falls back to `StandardCLayout` · ✓ **Fatal if a declared strategy is unregistered — never guesses layout** · ✓ Exposes capability gaps instead of inventing defaults · ✓ Immutable, thread-safe, O(1) hot reads · ✓ **The only module that reads KB JSON**

### `IPluginManager`
✓ Validates manifests **before executing plugin code** · ✓ Enforces contract-compat ranges · ✓ Isolates plugins · ✓ **A crashing/hanging plugin never crashes/hangs the host** · ✓ Capability negotiation ⇒ graceful degradation · ✓ **Unloading AI leaves the product fully functional** · ✓ Load order never affects results

### `IDiagnosticService`
✓ **The single path for every error/warning** · ✓ All 6 normalization steps (mandatory) · ✓ **No paths/timestamps/PIDs/locale in persisted messages** · ✓ Byte-identical diagnostics across OSes/locales/threads · ✓ Content-hash ids ⇒ dedupable/diffable · ✓ Race-free `occurrenceCount` · ✓ **Rejects AI-origin diagnostics** · ✓ Cheap enough to call freely

### `IProjectKnowledgeModel`
✓ Persists all 35 entities, revision-scoped · ✓ **Atomic commit** · ✓ **Immutable after publish** · ✓ All `Ref<>` resolve; ownership enforced (OI1/OI6) · ✓ Deterministic type interning · ✓ **`ImpactOf` terminates on cyclic graphs**; truncation reported · ✓ Snapshot-consistent lock-free reads · ✓ **Never stores the AST or a `CompilerProfile`**

### `ISourceResolver`
✓ Resolves effective settings (defaults ⊕ `CompileCommand`) · ✓ 2 variants ⇒ **2 TUs** with different macro environments · ✓ Seeds predefined macros from the profile · ✓ Profile-driven include search — **no hard-coded order** · ✓ Records **how** each include resolved · ✓ **Terminates on circular includes** · ✓ `inputHash` ⇒ per-file invalidation · ✓ Missing include reports **every path tried**

### `ILexer`
✓ Classifies **every** extension token via the profile — **no hard-coded list** · ✓ **No compiler name** · ✓ Byte-exact `SourceSpan`s · ✓ Recovers from lexical errors · ✓ **Locale-invariant** · ✓ Stateless, thread safe, >10 MB/s/core · ✓ `TokenStream` never escapes L2

### `IParser`
✓ **No compiler name, no hard-coded extension list** · ✓ Every extension resolved via a profile hook · ✓ **Inline asm stays opaque** · ✓ Intrinsics parse as normal calls · ✓ Neutral `Statement`/`Expression` summaries with valid spans · ✓ Recovers from syntax errors; degrades on unknown pragmas/attributes · ✓ **No stack overflow on deep nesting** · ✓ **AST never escapes L2** · ✓ Same source + different profile ⇒ different handling, **no code change**

### `ISemanticResolver`
✓ Interns types deterministically · ✓ **Computes NO layout — delegates to `ILayoutStrategy`** · ✓ **No offset arithmetic, no compiler name** · ✓ **Never guesses an offset** (un-layoutable ⇒ `Error`) · ✓ Infers + persists parameter directions · ✓ Builds `CallSite`s and `Reference`s · ✓ **Terminates on cyclic types**; **typedef cycle errors** · ✓ Lowers to the DB and **releases the AST**

### `ICallGraphAnalyzer`
✓ Bounded transitive slice · ✓ **Terminates on direct + mutual recursion** · ✓ **Uses `IGraphTraversal`** · ✓ Iterative — no stack overflow · ✓ Classifies external/indirect/intrinsic/unresolved · ✓ **Reports truncation honestly** · ✓ Recursion is **Info, not an error** · ✓ Creates no `CallSite`s

### `IDependencyAnalyzer`
✓ Discovers **every** need · ✓ Classifies each — **never silently drops one** · ✓ Intrinsics from **profile data** — no hard-coded list · ✓ **Fails loudly** when an intrinsic has no replacement strategy · ✓ Flags indirect callees · ✓ Records `reason` + `originCallSites` (explainable) · ✓ Honors `isolationPolicy` · ✓ **Propagates slice truncation**

### `IInterfaceAnalyzer`
✓ Owns `TestEnvironment` · ✓ Inputs/outputs **derived** from directions + references (never guessed) · ✓ Changing `isolationPolicy` re-derives dependencies · ✓ **No unsatisfied `MustStub` may reach `Built`** · ✓ **Re-analysis preserves user test cases** (flags, never deletes) · ✓ Terminates on recursive UUTs · ✓ **Stable input/output ordering** (= stable driver layout)

### `IStubGenerator`
✓ Stubs every stubbable dependency · ✓ Controllable + observable · ✓ **`Stub` model has no compiler syntax** — only the artifact does · ✓ Spelling **only** via `IEmitDialect` · ✓ Intrinsics from **`replacementStrategy`** — never hard-coded · ✓ **Fails loudly** with no strategy · ✓ **Struct signatures use strategy-computed layout** · ✓ **Test-data changes never regenerate**

### `IDriverGenerator`
✓ Arranges inputs / invokes / captures outputs · ✓ **Marshals with strategy-computed layout** (offsets match the target) · ✓ `CallingConventionPlan` from `IEmitDialect` for on-target · ✓ Programs stubs per case · ✓ Embeds coverage hooks · ✓ 🎯 **Data-parameterized: adding test cases ⇒ NO regeneration, NO recompile** · ✓ **No compiler syntax in this module** · ✓ Byte-identical output ⇒ stable hash

### `ISkeletonGenerator`
✓ A typed slot for every input/output · ✓ **Boundary hints derived from `Type`/ABI — never from AI, never hard-coded** · ✓ Enum ⇒ one partition per constant · ✓ Nested slot trees **depth-bounded**; terminate on self-referential types · ✓ `authoritative = true` · ✓ **Works identically with AI uninstalled** · ✓ **Never calls AI**

### `ICompilerAdapter`
✓ Neutral capabilities → real flags · ✓ **Raw flags exist ONLY here** · ✓ Honors `requiredForUnitTesting` · ✓ Uses each TU's **effective** settings · ✓ **Mandatory timeout — a hung compiler never hangs the pipeline** · ✓ **Normalizes all tool output** · ✓ Reports (never drops) an unsupported capability · ✓ **AI never influences a command line** · ✓ Adding a compiler = **no core code**

### `ILinkerAdapter`
✓ Links UUT + stubs + driver + runtime into a **runnable executable** · ✓ **Linker flags only here** · ✓ **Stub reliably overrides a library symbol** (deterministic link order) · ✓ Unresolved-symbol diagnostic **names the symbol** · ✓ **Timeout enforced** · ✓ Reports section overflow/duplicates/veneers actionably

### `ITestEnvironmentBuilder`
✓ **Gates**: refuses an env with unsatisfied deps · ✓ Drives compile+link **via plugins** · ✓ **No flags, no compiler names** · ✓ Cache keyed on source+flags+profile+plugin set — **no false hits** · ✓ Incremental ∝ dirty set · ✓ 🎯 **Adding a `TestCase` ⇒ NO rebuild** · ✓ Timeouts · ✓ Records toolchain+plugin versions

### `ITestRunner`
✓ Runs on host/sim/hardware/remote **via launcher plugins** · ✓ Feeds `TestCase` data — **no rebuild per case** · ✓ Decodes the neutral protocol · ✓ Compares per `compareRules` · ✓ **Isolates failures** (a crash ≠ lost results) · ✓ Timeouts + crash capture · ✓ **Immutable `TestExecution`**; re-run ⇒ new record · ✓ **AI never influences a verdict**

### `ICoverageProvider`
✓ Statement/branch/**MC-DC**/function/call · ✓ **Declares capabilities honestly — never fabricates a metric** · ✓ Native **and** source-instrumentation modes · ✓ **Never modifies user source**; preserves `#line` fidelity · ✓ **Errors on a map/binary mismatch** — never mismaps · ✓ **Aggregation is order-independent** · ✓ **Pure decode+map — no AI**

### `IReportGenerator`
✓ **Depends only on the DB snapshot** — no `CompilerProfile`, no AST · ✓ Renders via **exporter plugins** · ✓ Every figure traces to executions/coverage in the same revision · ✓ **AI annotations labeled + excluded from every figure** · ✓ **Call trees render recursion as a marker — never hang** · ✓ Absent coverage ⇒ **"not measured", never 0 %** · ✓ **Same revision ⇒ byte-identical output**

### `IAIProvider`
✓ **Product works perfectly with this plugin uninstalled** · ✓ **Never parses C** · ✓ **Never generates a compiler/linker command** · ✓ **Never produces a `Diagnostic`** · ✓ **Never determines a verdict/coverage number/report figure** · ✓ All output `authoritative = false` until **human** acceptance · ✓ **No auto-accept path** · ✓ **Sends only derived data — no raw source** · ✓ **Never on the critical path** · ✓ **No deterministic module imports it**

---

## Part C — The four "if this fails, stop everything" tests

| # | Test | Proves |
|---|---|---|
| **1** | Uninstall AI ⇒ full pipeline completes, **byte-identical** | ADR-004 / D2 |
| **2** | Run twice ⇒ **byte-identical** everything | D1 |
| **3** | Cycle corpus (recursion, self-referential structs, include cycles) ⇒ **nothing hangs or overflows** | ADR-011 |
| **4** | **Add GCC ⇒ zero core change** | ADR-001/002/010 |

> If any of these four ever fails, it is **not** a bug in a module — it is a **breach of the architecture**. Stop, escalate, and fix the breach, not the symptom.
