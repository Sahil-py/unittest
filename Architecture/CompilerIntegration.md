# Compiler Integration

> **Version:** 1.1
> **Modified because:** Accepted Findings **AR-17 — Compiler Layout Strategy** and **AR-15 — Diagnostic Entity**
> **Reason:** (AR-17) Record-layout *rules* are compiler-specific algorithms. They join the compiler abstraction as a **fifth** plugin capability — `ILayoutStrategy` — selected by profile **data** (`LayoutRules`), so the Semantic Resolver stays compiler independent. (AR-15) `IToolchainAdapter.ParseDiagnostics` now produces the real, normalized `Diagnostic` entity rather than an undefined `DiagnosticSet`.
> **Backward Compatibility:** **Additive.** Existing interfaces keep their members; `ICompilerProfile` gains `LayoutRules`, `ICompilerPlugin` gains `Layout`. A plugin that supplies no strategy resolves to the built-in `StandardCLayout` (v1.0-identical behavior).
> **Migration Notes:** See [MigrationNotes.md](../MigrationNotes.md#ar-17--compiler-layout-strategy).

How CAN Do It supports many compilers (TASKING, GCC, Clang, MSVC, IAR, TI, Green Hills, Keil) without a single compiler name leaking into the core. Two mechanisms, cleanly separated:

- **Compiler Profile = DATA** (the Knowledge Base): *what* the compiler knows — types, ABI, **layout rules**, keywords, macros, pragmas, attributes, intrinsics, flags, executables, include search.
- **Toolchain Adapter + Layout Strategy = BEHAVIOR** (a plugin): *how* to actually invoke that compiler's binaries, parse its output, and **apply its record-layout rules**.

---

## 1. The compiler abstraction

```
                        ┌─────────────────────────────────────────┐
                        │           L0 Contracts                   │
                        │  ICompilerProfile   IToolchainAdapter    │
                        │  ICompilerDetector  ICompilerPlugin      │
                        └───────────────▲───────────────▲──────────┘
             data (JSON) │                               │ behavior (code)
        ┌────────────────┴───────┐             ┌─────────┴──────────────┐
        │ Compiler Profile        │             │ Compiler Plugin         │
        │ Provider (loads/validates│             │ (Toolchain Adapter +    │
        │  Knowledge Base)         │             │  Detector rules +       │
        └──────────┬───────────────┘             │  emit dialect)          │
                   │ serves ICompilerProfile      └───────────┬────────────┘
                   ▼                                          │ implements
   CompilerProfiles/                                          ▼
     Tasking/*.json   GCC/*.json   IAR/*.json ...     Tasking.Plugin  GCC.Plugin ...
   (Knowledge Base = source of truth)                 (invoke ctc/gcc/iccarm, parse errors)
```

A **Compiler Plugin** bundles: (a) a reference to its Profile data, (b) a `IToolchainAdapter`, (c) `ICompilerDetector` rules, (d) an `IEmitDialect` (how generated stubs/drivers should be spelled for this compiler), and **(e, v1.1) an `ILayoutStrategy`** (how this compiler lays out records). The core only ever sees the five interfaces.

---

## 2. Contracts (public interfaces)

```csharp
// L0 — data view of a compiler (backed by the Knowledge Base JSON)
interface ICompilerProfile {
    CompilerIdentity Identity { get; }            // name, vendor, version, target/arch
    IAbiModel Abi { get; }                         // sizes, alignment, endianness, signedness
    ILayoutRules LayoutRules { get; }              // v1.1 (AR-17): WHICH layout strategy + its parameters (DATA)
    IReadOnlyKeywordTable Keywords { get; }        // __-keywords, qualifiers, classification + policy
    IReadOnlyMacroTable PredefinedMacros { get; }  // seed set for the preprocessor
    IReadOnlyPragmaTable Pragmas { get; }          // ignore/preserve semantics
    IReadOnlyAttributeTable Attributes { get; }
    IIntrinsicCatalog Intrinsics { get; }          // prototype + stub/replacement strategy
    IFlagCatalog Flags { get; }                    // categorized compiler/linker/assembler options
    IToolchainDescriptor Toolchain { get; }        // executables, extensions, invocation shapes
    IIncludeSearchPolicy IncludeSearch { get; }    // ordered search algorithm + env vars
    LanguagePolicy Language { get; }               // C standard, extension enable/disable, dialect
}

// L0 — behavior: run the real toolchain
interface IToolchainAdapter {
    CompileResult Compile(CompileRequest req, ProfileContext ctx);
    AssembleResult Assemble(AssembleRequest req, ProfileContext ctx);
    LinkResult Link(LinkRequest req, ProfileContext ctx);
    IReadOnlyList<Diagnostic> ParseDiagnostics(RawToolOutput output);  // v1.1 (AR-15): produces the
                                                 // real Diagnostic entity, already NORMALIZED
                                                 // (origin=Toolchain, nativeCode kept, absolute paths /
                                                 // timestamps / PIDs stripped, raw bytes -> rawArtifact).
    ToolchainProbe Probe();                                  // version/paths for detection
}

// L0 — behavior: HOW this compiler lays out records (v1.1, AR-17)
// The ALGORITHM. Parameterized by profile DATA (Abi + LayoutRules). Lives in the compiler plugin.
// A built-in `StandardCLayout` serves conforming compilers; exotic rules (e.g. TASKING halfword/word
// packing) ship as that plugin's strategy. The Semantic Resolver NEVER computes offsets itself.
interface ILayoutStrategy {
    StrategyId Id { get; }                                   // e.g. "StandardCLayout", "TriCoreRecordLayout"
    RecordLayout ComputeLayout(RecordShape shape, IAbiModel abi, ILayoutRules rules);
      // MUST be deterministic and total (invariant D1): same inputs => same layout, always.
      // On an un-layoutable record: raise a Semantic Diagnostic (Error). NEVER guess an offset.
}

// L0 — detection rules (data-driven; no hard-coded compiler branches in core)
interface ICompilerDetector {
    IReadOnlyList<DetectionSignal> Signals { get; }  // exe names, macro fingerprints, flag dialects
    DetectionScore Score(BuildFacts facts, FileInventory files);
    ProfileRef? Resolve(DetectionScore score);
}

// L0 — how to spell generated code for THIS compiler
interface IEmitDialect {
    string RenderStubSignature(FunctionSymbol f, EmitOptions o);
    string RenderInterruptShim(FunctionSymbol f, EmitOptions o); // e.g. expose ISR as plain fn
    string RenderIntrinsicStub(IntrinsicRef i);
    CallingConventionPlan PlanCall(FunctionSymbol f);            // ABI marshaling for on-target
    string RenderPragma(PragmaRef p);
}

// L0 — the bundle
interface ICompilerPlugin : IPlugin {
    CompilerIdentity Identity { get; }
    ICompilerProfile Profile { get; }
    IToolchainAdapter Toolchain { get; }
    ICompilerDetector Detector { get; }
    IEmitDialect Emit { get; }
    ILayoutStrategy? Layout { get; }   // v1.1 (AR-17): null => core falls back to StandardCLayout
}
```

The core modules take `ICompilerProfile`, `IToolchainAdapter`, `IEmitDialect`, and **`ILayoutStrategy`** by **injection**. They never see `TaskingPlugin` or `GccPlugin`.

### (v1.1, AR-17) Where layout knowledge lives — the three-way split
| Layer | Kind | Holds | Example (TASKING) |
|---|---|---|---|
| **CompilerProfile** | **Data** | `Abi` (sizes/alignment) + `LayoutRules` (strategy id + parameters) | `layout_rules.json`: `strategy:"TriCoreRecordLayout"`, `halfwordPacking:{enabled:true}` |
| **Compiler Layout Rules** | **Strategy (plugin behavior)** | The algorithm applying those rules | `TriCoreRecordLayout` implements halfword/word packing, `__sfrbit*` access widths |
| **Semantic Resolver** | **Compiler-independent consumer** | Calls `ComputeLayout(...)`, stores the neutral result | contains **no** offsets, **no** compiler branch |

This is the fix for AR-17: a compiler whose bit-field or packing rules differ (MSVC vs GCC straddling; TASKING's halfword packing) supplies its **own strategy in its own plugin**. The core is unchanged, and the "compiler-independent Semantic Resolver" claim becomes true rather than aspirational.

---

## 3. Detection (Stage 3) — data-driven, not branchy

The Detector composes **signals** contributed by installed plugins:

| Signal kind | Example (data, lives in the plugin/profile) |
|---|---|
| Executable fingerprint | `ctc/cctc/astc/ltc` ⇒ TASKING; `gcc/ld` ⇒ GCC; `iccarm/ilinkarm` ⇒ IAR |
| Predefined-macro fingerprint | `__TASKING__`, `__CTC__`, `__CORE_TC18__`; `__GNUC__`; `__ICCARM__`; `__TI_COMPILER_VERSION__` |
| Flag dialect | `--core=`, `--iso=` (TASKING) vs `-std=`, `-m…` (GCC) |
| Path/layout signature | toolset install paths, LSL/linker-script conventions |
| Build-file evidence | command lines harvested by the Scanner |

The core runs a **generic scoring loop** over all plugin signals; the *winning* `ProfileRef` is user-confirmable. Adding a compiler = adding a plugin with signals + a Profile; **no core edit**.

---

## 4. Invocation model (Stage 14)

The **Build Orchestrator** builds a compiler-neutral `CompileRequest`/`LinkRequest` (inputs, output kind, defines, include dirs, coverage-instrumentation request, debug/opt intent expressed as **capabilities**, not flags). The `IToolchainAdapter` translates capabilities → concrete flags using the Profile's **Flag Catalog** categories:

```
capabilities:  { debug: full, optimize: none, inlining: off, define: [...],
                 includeDirs: [...], coverageInstrument: statement+branch }
        │  IToolchainAdapter.Compile(...)      Profile.Flags (categorized)
        ▼
TASKING:  ctc  -g -O0 --optimize=-inline -D... -I... -o u.src ; astc ... ; ltc -d board.lsl ...
GCC:      gcc  -g -O0 -fno-inline --coverage -D... -I... -c u.c -o u.o ; gcc ... -o test.elf
```

The core expresses **intent**; the adapter + profile express **syntax**. Coverage instrumentation intent is likewise translated per compiler (native `--coverage`, or CAN Do It source-instrumentation when the compiler lacks it — see `Coverage.md`).

---

## 5. Target execution is also pluggable

Running the produced executable is **not** the compiler's job. A separate `ITargetLauncher` plugin family handles host process, instruction-set simulator, or hardware/debugger (see `TestExecution.md`). A compiler plugin may *ship with* a recommended launcher but does not embed one.

---

## 6. What each new compiler must provide

To add e.g. **IAR**:
1. A **Compiler Profile** (Knowledge Base) under `CompilerProfiles/IAR/…` — same schema as TASKING.
2. `IToolchainAdapter` for `iccarm/ilinkarm` (compile/link/parse-diagnostics/probe).
3. `ICompilerDetector` signals (`__ICCARM__`, exe names, flag dialect).
4. `IEmitDialect` for IAR spellings (`__interrupt`, `#pragma vector`, intrinsics, packing).
5. (Optional) a recommended `ITargetLauncher` (e.g. C-SPY/simulator).

Nothing in L0–L4 changes. This is the **Open/Closed Principle** in practice.

---

## 7. Golden constraints

- The **core must contain no compiler name.** A CI grep test forbids strings like `"TASKING"`, `"gcc"`, `"iar"` outside `CompilerProfiles/**` and `plugins/**`.
- All compiler variance is **data (Profile)** + **plugin behavior (Adapter/Detector/Emit)**.
- The Profile is **immutable and validated** at load; a malformed profile fails fast with a schema error, never a silent wrong build.
- See `CompilerProfileUsage.md` for exactly which fields each core module reads.
