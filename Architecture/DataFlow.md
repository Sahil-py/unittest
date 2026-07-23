# Data Flow — Project Import to Reports

End-to-end pipeline. Each stage lists: **input → transform → output → owner → uses Profile? → uses AST? → deterministic?**. The pipeline is orchestrated by the **Workflow Engine**; data is handed between stages through the **Project Database** and **Artifact Store**.

---

## 1. The pipeline

```
Import Project
     ↓
Project Scanner ───────────────▶ file inventory + build-file facts
     ↓
Compiler Detection ────────────▶ ProfileRef (compiler+version+target)
     ↓
Compiler Profile (Provider) ───▶ immutable ICompilerProfile
     ↓
Preprocessor ──────────────────▶ preprocessed TUs + macro trace
     ↓
Lexer ─────────────────────────▶ token streams
     ↓
Parser ────────────────────────▶ AST (per TU, transient)
     ↓
Semantic/Symbol Resolver ──────▶ resolved, typed model
     ↓
Project Database (lowering) ───▶ canonical project model (persisted)
     ↓
Interface Analysis ────────────▶ testable units, stubbable deps, call graph
     ↓
Stub Generation ───────────────▶ stub/mock sources
     ↓
Driver Generation ─────────────▶ harness/driver sources
     ↓
Skeleton Generation ───────────▶ empty test-case scaffolds
     ↓
Compiler Manager (Build) ──────▶ instrumented test executable
     ↓
Test Execution ────────────────▶ results (pass/fail, actual values, logs)
     ↓
Coverage ──────────────────────▶ coverage model mapped to source
     ↓
Reports ───────────────────────▶ report artifacts (HTML/JSON/PDF/JUnit…)
```

Optional side-car after the DB is populated and after runs complete: **AI Advisor** reads snapshots and proposes test vectors / explanations (never blocks the pipeline).

---

## 2. Stage-by-stage

### Stage 1 — Import Project
- **Input:** a workspace path, an existing IDE/build project (e.g. a `.sln`, Makefile, Eclipse `.cproject`), or an explicit source set + include paths.
- **Transform:** normalize into an `ImportRequest` (roots, include dirs, defines, excludes, intended compiler hint).
- **Output:** `ImportRequest` DTO.
- **Owner:** App API / Workflow. **Profile:** no. **AST:** no. **Deterministic:** yes.

### Stage 2 — Project Scanner
- **Input:** `ImportRequest`.
- **Transform:** enumerate translation units, headers, libraries; read build files to harvest include paths, macro defines, and compiler command lines when present; classify files (source/header/asm/lib/script).
- **Output:** `FileInventory` + `BuildFacts` (candidate flags, include order, defines).
- **Owner:** Project Scanner. **Profile:** no. **AST:** no. **Deterministic:** yes.
- *Note:* the Scanner does **not** interpret compiler flags semantically — it only harvests evidence for the Detector.

### Stage 3 — Compiler Detection
- **Input:** `BuildFacts` + `FileInventory` + optional user override.
- **Transform:** apply **data-driven detection rules** (executable names like `ctc/cctc/ltc`, predefined-macro fingerprints, path signatures, flag dialects) to score candidate compilers/versions/targets.
- **Output:** `ProfileRef { compiler, version, target, confidence }` (user-confirmable).
- **Owner:** Compiler Detector. **Profile:** reads registry to match. **AST:** no. **Deterministic:** yes.

### Stage 4 — Compiler Profile
- **Input:** `ProfileRef`.
- **Transform:** the **Profile Provider** loads, schema-validates, merges (base + overrides), and caches the Compiler Knowledge Base for that ref, exposing it as an **immutable** `ICompilerProfile` (types, sizes/ABI, keywords, macros, pragmas, attributes, intrinsics, flags, toolchain executables, include-search rules).
- **Output:** `ICompilerProfile` handle.
- **Owner:** Compiler Profile Provider. **Profile:** *is* the profile host. **AST:** no. **Deterministic:** yes.

### Stage 5 — Preprocessor
- **Input:** TUs + include paths + `ICompilerProfile` (predefined macros seed set, include-search order, macro/pragma semantics).
- **Transform:** expand macros, resolve `#include` per the profile's search algorithm, evaluate conditionals using the profile's **seeded predefined macros** (e.g. `__STDC_VERSION__`, target/core macros).
- **Output:** preprocessed TUs + a **macro/expansion trace** (for reporting & AI context).
- **Owner:** Preprocessor. **Profile:** yes. **AST:** no. **Deterministic:** yes.

### Stage 6 — Lexer
- **Input:** preprocessed TUs + `ICompilerProfile` keyword/extension table.
- **Transform:** produce tokens, treating profile-declared extension keywords (all the `__`-prefixed tokens) as keywords rather than identifiers; handle profile-specified lexical quirks (e.g. multibyte string modes) via configuration flags only.
- **Output:** `TokenStream` per TU.
- **Owner:** Lexer. **Profile:** yes (table only). **AST:** no. **Deterministic:** yes.

### Stage 7 — Parser
- **Input:** `TokenStream` + `ICompilerProfile` (keyword/attribute/qualifier classification, "ignore/preserve/transform" policy).
- **Transform:** build the **AST**. The parser is **compiler-blind**: any construct it doesn't recognize as standard C is resolved by *asking the profile* how to classify/handle the token (keyword vs attribute vs qualifier; ignorable vs layout-affecting). It never contains a compiler name.
- **Output:** `Ast` (transient, per TU).
- **Owner:** Parser. **Profile:** yes (classification). **AST:** produces. **Deterministic:** yes.

### Stage 8 — Semantic / Symbol Resolver
- **Input:** `Ast` + `ICompilerProfile` (data-type sizes, alignment, ABI, memory-qualifier semantics).
- **Transform:** bind names, resolve types, compute `sizeof`/alignment/layout using the **profile's ABI model** (e.g. 32-bit `int` with 16-bit alignment, 32-bit pointers), attach placement/qualifier metadata, resolve overloads where profile enables them.
- **Output:** a **resolved, typed semantic model** (still AST-shaped, now annotated).
- **Owner:** Semantic Resolver. **Profile:** yes (ABI). **AST:** consumes/annotates. **Deterministic:** yes.

### Stage 9 — Project Database (Lowering)
- **Input:** resolved semantic model per TU.
- **Transform:** **lower** the AST into the canonical, query-optimized project model (functions, params, types, structs/enums/typedefs, globals, macros, files, references, call graph). AST is discarded after lowering (kept only as optional cached blobs).
- **Output:** persisted **canonical project model** (versioned).
- **Owner:** Project Database. **Profile:** no. **AST:** consumes (last consumer). **Deterministic:** yes.

### Stage 10 — Interface Analysis
- **Input:** canonical model (via DB).
- **Transform:** for a chosen **unit under test (UUT)**, compute the *testable interface*: entry functions, parameters/returns (with types from the model), global inputs/outputs, external symbols that must be **stubbed**, and the local **call graph**; classify each dependency (internal / stub / library / intrinsic).
- **Output:** `InterfaceModel` per UUT.
- **Owner:** Interface Analyzer. **Profile:** reads type facts. **AST:** no (uses model). **Deterministic:** yes.

### Stage 11 — Stub Generation
- **Input:** `InterfaceModel` + `ICompilerProfile` (emit syntax, calling convention, intrinsic replacement strategies).
- **Transform:** generate **stub/mock** source for each external symbol (recordable calls, programmable returns, out-params), including host **emulation of intrinsics** the profile marks as needing stubs.
- **Output:** stub source artifacts + a `StubModel` (what's stubbed, control surface).
- **Owner:** Stub Generator. **Profile:** yes. **AST:** reads model. **Deterministic:** yes.

### Stage 12 — Driver Generation
- **Input:** `InterfaceModel` + `StubModel` + `ICompilerProfile` (calling convention, ABI marshaling for on-target).
- **Transform:** generate the **test harness**: `main`/entry, per-test setup/teardown, argument marshaling, invocation of the UUT, capture of return/out-values, hooks to the coverage runtime and result channel.
- **Output:** driver source artifacts + a `DriverModel`.
- **Owner:** Driver Generator. **Profile:** yes. **AST:** reads model. **Deterministic:** yes.

### Stage 13 — Skeleton Generation
- **Input:** `InterfaceModel` (+ optional profile hints).
- **Transform:** produce **empty test-case scaffolds** (one per entry function): input slots, expected-output slots, boundary placeholders — for a human or the AI Advisor to fill.
- **Output:** skeleton artifacts + `TestCaseSkeleton[]` in the DB.
- **Owner:** Skeleton Generator. **Profile:** light. **AST:** reads model. **Deterministic:** yes.

### Stage 14 — Compiler Manager (Build)
- **Input:** UUT sources + stubs + driver + `ICompilerProfile` (executables, flag categories, include search) + coverage instrumentation request.
- **Transform:** the **Build Orchestrator** asks the compiler's **Toolchain Adapter plugin** to compile/assemble/link into a **test executable**, injecting profile-driven flags (debug, no-inline for coverage, defines) and coverage instrumentation.
- **Output:** `BuildArtifact` (executable + map + build log) in the Artifact Store.
- **Owner:** Build Orchestrator (delegates to Compiler plugin). **Profile:** yes (flags/exe). **AST:** no. **Deterministic:** yes.

### Stage 15 — Executable → Test Execution
- **Input:** `BuildArtifact` + test vectors (from skeletons/user/AI-accepted) + `ITargetLauncher` plugin (host process / instruction-set simulator / hardware/debugger).
- **Transform:** launch on the chosen target, feed vectors, capture actual returns/out-values, stdout, and the coverage data stream; compare against expected values.
- **Output:** `ExecutionResult[]` (pass/fail, actuals, logs, coverage stream ref).
- **Owner:** Test Executor (delegates to Launcher plugin). **Profile:** no. **AST:** no. **Deterministic:** yes (given fixed vectors/target).

### Stage 16 — Coverage
- **Input:** coverage data stream + coverage map (from instrumentation) + `ICoverageProvider` plugin.
- **Transform:** decode raw coverage, map to source lines/branches/MC-DC per the map, aggregate across runs.
- **Output:** `CoverageModel` (statement/branch/MC-DC/function/call coverage) in the DB.
- **Owner:** Coverage Engine (delegates to Coverage plugin). **Profile:** instrumentation rules. **AST:** map only. **Deterministic:** yes.

### Stage 17 — Reports
- **Input:** results + coverage + project model (via DB).
- **Transform:** the **Report Engine** builds a `ReportModel`; **Exporter plugins** render formats (HTML dashboard, JSON, PDF, JUnit/CI, coverage XML). Optionally surfaces *accepted* AI advice as annotations.
- **Output:** report artifacts.
- **Owner:** Report Engine (delegates to Export plugins). **Profile:** no. **AST:** no. **Deterministic:** yes.

---

## 3. Incremental & re-run flows

- **Edit a source file:** Scanner marks TU dirty → re-preprocess/lex/parse/resolve **only that TU** → DB updates the affected symbols → event `UnitParsed` invalidates dependent `InterfaceModel`s → generators regenerate only impacted artifacts → build is incremental → only affected tests re-run.
- **Change a test vector:** skip stages 1–14; only Executor→Coverage→Report re-run.
- **Change the compiler/target:** re-resolve the `ProfileRef`; only Profile-dependent stages (5–8, 11–16) re-run; the AST/DB structure is largely reusable except ABI-dependent facts.

Invalidation is driven by the **dependency edges recorded in the DB** (file→TU→symbol→interface→artifact→build→run→coverage→report), so incremental runs are precise and deterministic.

---

## 4. Where the Compiler Knowledge Base is touched

Only through the **Profile Provider** (Stage 4), and only by the stages marked *Profile: yes* above (5,6,7,8,10,11,12,14,16 and Detector at 3). No other stage — notably the DB, Interface Analyzer's graph logic, Executor, Report — needs compiler knowledge. See `CompilerProfileUsage.md`.
