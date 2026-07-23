# Compiler Profile Usage

> **Version:** 1.1
> **Modified because:** Accepted Finding **AR-17 — Compiler Layout Strategy**
> **Reason:** The KB gains `layout_rules.json`, and the Profile Provider gains a `LayoutRules` surface. Record layout is no longer implied to be a Semantic-Resolver algorithm parameterized by `Abi`; it is profile **data** that selects a registered **`ILayoutStrategy`**.
> **Backward Compatibility:** **Additive.** One new KB artifact and one new provider surface. Profiles without `layout_rules.json` resolve to the built-in `StandardCLayout` strategy (v1.0-identical results). No existing surface changes.
> **Migration Notes:** See [MigrationNotes.md](../MigrationNotes.md#ar-17--compiler-layout-strategy).

Maps the **Compiler Knowledge Base** (source of truth: `CompilerProfiles/<Compiler>/*.json`, e.g. the TASKING KB) to the modules that consume each part. **No module reads the JSON directly** — the **Profile Provider** loads/validates/caches it and serves an immutable `ICompilerProfile`.

---

## 1. Provider responsibilities

```csharp
interface ICompilerProfileProvider {
    ICompilerProfile Get(ProfileRef reference);          // load+validate+cache (immutable)
    ValidationReport Validate(ProfileRef reference);      // schema + cross-file consistency
    IReadOnlyList<ProfileRef> Available();                // for detection/UI
    ProfileCapabilities Capabilities(ProfileRef r);       // feature flags derived from data
}

// v1.1 (AR-17): layout rules are DATA on the profile; the ALGORITHM is a registered strategy.
interface ICompilerProfile {
    Abi          Abi          { get; }   // scalar facts (sizes/alignment/endianness)
    LayoutRules  LayoutRules  { get; }   // NEW: which strategy + its parameters
    /* …Keywords, Pragmas, Attributes, Intrinsics, Flags, Toolchain, IncludeSearch… */
}
```
- **Load & merge:** base profile + version overrides + user overlays → one view.
- **Validate:** JSON-schema + cross-reference checks (e.g. every intrinsic `stubRequired` has a `replacementStrategy`; every flag has a category).
- **(v1.1) Resolve the layout strategy:** `LayoutRules.strategy` must name a strategy registered with the Plugin Host. If it does not resolve, the Provider raises a **`Profile` `Diagnostic` of severity `Fatal`** — a profile whose layout cannot be computed is unusable, and guessing offsets is never acceptable.
- **Cache:** immutable, keyed by `ProfileRef`; hot-reload in dev, pinned in CI for determinism.
- **Version-aware:** the `MISSING_INFORMATION.md` gaps become explicit `ProfileCapabilities` flags so consumers can degrade gracefully rather than guess.

---

## 2. KB file → consumer matrix

| Knowledge Base artifact | Provider surface (`ICompilerProfile.*`) | Consuming module(s) | Purpose |
|---|---|---|---|
| `compiler_profile.json` | `Identity`, `Language` | Detector, Provider, Build Orchestrator, UI | identity, extensions, defaults, C standard |
| `executables.json` | `Toolchain` | Build Orchestrator, Toolchain Adapter | exe names, I/O extensions, env vars, invocation shapes |
| `compiler_flags.json` | `Flags` (compile) | Build Orchestrator, Coverage | intent→flag translation, `requiredForUnitTesting` tags |
| `linker_flags.json` | `Flags` (link) | Build Orchestrator | link/locate flags, LSL, libraries |
| `assembler_flags.json` | `Flags` (assemble) | Build Orchestrator | assembler flags |
| `predefined_macros.json` | `PredefinedMacros` | Preprocessor, Parser (conditional) | seed set for `#if/#ifdef` fidelity |
| `keywords.json` | `Keywords` | Lexer, Parser, Semantic Resolver | classify `__`-tokens; ignore/preserve/transform policy; AST inclusion |
| `pragmas.json` | `Pragmas` | Parser, Semantic Resolver, Generators | ignore vs must-preserve; layout/section effects |
| `attributes.json` | `Attributes` | Parser, Semantic Resolver, Generators | attribute semantics, GCC-equivalence, layout impact |
| `data_types.json` | `Abi` | Semantic Resolver, Interface Analyzer, Stub/Driver Gen | sizes, alignment, signedness, endianness, struct packing |
| `layout_rules.json` **(v1.1)** | `LayoutRules` | **`ILayoutStrategy`** (in the compiler plugin), invoked by Semantic Resolver | **record-layout *rules*: bit-field allocation/straddling/order, packing semantics, tail padding, TASKING halfword/word packing. Selects + parameterizes a registered layout strategy — see AR-17.** |
| `memory_qualifiers.json` | `Keywords`/`Abi` | Semantic Resolver, Generators | placement metadata (near/far/aN, core assoc) |
| `intrinsic_functions.json` | `Intrinsics` | Stub Generator, Semantic Resolver | recognize intrinsics; host emulation/stub strategy |
| `parser_notes.md` | policy flags in `Keywords`/`Pragmas` | Parser, Semantic Resolver | must-understand / may-ignore / preserve / transform rules |
| `runtime.md` | `Toolchain`/`Abi` | Driver Gen, Build Orchestrator | calling convention, CRT/startup, libraries |
| `linker.md` | `Toolchain` | Build Orchestrator | LSL, copy tables, linker labels |
| `build_process.md` | `Toolchain` | Build Orchestrator | phase pipeline, dependency generation |
| `include_search.md` | `IncludeSearch` | Preprocessor | ordered include search algorithm |
| `missing_information.md` | `ProfileCapabilities` (gaps) | all consumers | explicit "unknown → degrade" flags |

> The prose `.md` files are **normalized into data** at profile-build time (or read as structured front-matter) so consumers get *data*, not free text. The Provider is the single place that turns KB documents into `ICompilerProfile` fields.

---

## 3. Which modules use the Profile (Q7)

Preprocessor · Lexer · Parser · Semantic Resolver · Interface Analyzer (type facts) · Stub Generator · Driver Generator · Skeleton Generator (light) · Build Orchestrator · Coverage Engine (instrumentation constraints) · Compiler Detector (matching).

**Do NOT use the Profile:** Project Database, Test Executor, Report Engine, Plugin Host, Workflow Engine, Artifact Store, AI Advisor. (They operate on already-lowered, compiler-neutral data.)

---

## 4. Example: one field flowing through the system

`data_types.json → "int is 32-bit, 16-bit aligned; pointers always 32-bit"`

1. **Provider** exposes it as `Abi.SizeOf(int)=4`, `Abi.AlignOf(int)=2`, `Abi.PointerSize=4`.
2. **Semantic Resolver** uses it to compute struct layout and `sizeof` in the model.
3. **Interface Analyzer** reports parameter widths correctly.
4. **Stub/Driver Generators** marshal arguments with the right widths/alignment for on-target runs.
5. **Coverage/Report** never see it — they consume the resulting neutral model.

If the KB is wrong here, exactly these consumers are affected and no others — which is the whole point of centralizing compiler knowledge.

---

## 5. Rules

- **R1** Access only via `ICompilerProfileProvider`; never open JSON in a domain module.
- **R2** `ICompilerProfile` is **immutable**; consumers may cache references safely.
- **R3** Unknown/absent facts surface as `ProfileCapabilities` gaps (from `missing_information.md`), and consumers must handle "unknown" explicitly (e.g. Stub Generator emits a `TODO`/weak stub rather than guessing an intrinsic's behavior).
- **R4** Profiles are **versioned and pinned** per project for reproducibility (determinism invariant D1).
- **R5** The Provider is compiler-agnostic; it hosts *any* compiler's KB under the same schema.
