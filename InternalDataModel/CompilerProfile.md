# Entity: CompilerProfile

> **Version:** 1.1
> **Modified because:** Accepted Finding **AR-17 — Compiler Layout Strategy**
> **Reason:** v1.0 said struct/union layout was "computed by the Semantic Resolver from `CompilerProfile.abi`". But layout **rules** (bit-field allocation units, straddling, packing interaction, tail padding) differ *algorithmically* between compilers — not just by scalar sizes. Parameterizing one hard-coded algorithm by scalar ABI facts would bake a hidden compiler dependence into the "compiler-independent" core and silently mis-lay-out structs. Layout rules now become **profile data** selecting a **strategy**, so the Semantic Resolver stays compiler independent.
> **Backward Compatibility:** **Additive.** `abi` is retained unchanged. A new required-with-default `layoutRules` field is added; a profile without it resolves to the `StandardCLayout` strategy, which reproduces v1.0 behavior exactly. **MINOR** bump (1.0 → 1.1) for the IDM; the KB gains `layout_rules.json` (KB v1.1).
> **Migration Notes:** See [MigrationNotes.md](../MigrationNotes.md#ar-17--compiler-layout-strategy).

---

## Purpose
The **only** compiler-specific entity in the IDM. It carries all knowledge about a compiler/version/target — types & ABI, keywords, predefined macros, pragmas, attributes, intrinsics, flags, toolchain executables, and include-search policy. Every other entity stays compiler-neutral by pushing compiler flavor into a `metadata` bag whose *values* were derived from a `CompilerProfile`. Backed by the Compiler Knowledge Base (`CompilerProfiles/<Compiler>/*.json`).

## Owner module
**Compiler Profile Provider** (loads/validates/caches; serves immutable). No other module may author or mutate it.

## Lifecycle
`Loaded` → `Validated` (schema + cross-reference) → `Cached` (immutable) → `Pinned` to a BuildConfiguration/revision for reproducibility. Superseded only by a new profile version (new `id`).

## Unique identifier
`id` = `"profile:<compiler>/<version>/<target>"`. Example: `"profile:tasking/10.2r1/tc1.8"`.

## Fields
> Plus common envelope fields. This entity is **read-only** to all consumers.

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `compiler` | string | Compiler family (data, not a code branch) | No | Yes | — | `"tasking"` |
| `version` | string | Toolset version | No | Yes | — | `"10.2r1"` |
| `target` | string | Architecture/core | No | Yes | — | `"tc1.8"` |
| `abi` | AbiModel | Sizes/alignment/signedness/endianness/packing | No | Yes | — | `{intSize:4, intAlign:2, ptrSize:4, endian:"little"}` |
| **`layoutRules`** | **LayoutRules** | **(v1.1)** Record-layout *rules* + the strategy that applies them (see below) | **No** | **Yes** | **`{strategy:"StandardCLayout"}`** | `{strategy:"StandardCLayout", bitFieldAllocation:"…"}` |
| `keywords` | list<KeywordSpec> | Extension keywords + classification + handling policy | No | Yes | `[]` | `[{lexeme:"__near",kind:"MemoryQualifier",policy:"RecordMetadataThenDrop"}]` |
| `predefinedMacros` | map<string,string> | Seed macros for the preprocessor | No | Yes | `{}` | `{"__CTC__":"1"}` |
| `pragmas` | list<PragmaSpec> | Pragma semantics (ignore/preserve/effect) | No | Yes | `[]` | `[{name:"pack",effect:"Layout"}]` |
| `attributes` | list<AttributeSpec> | Attribute semantics + GCC-equivalence | No | Yes | `[]` | `[{name:"packed",layoutAffecting:true}]` |
| `intrinsics` | list<IntrinsicSpec> | Prototypes + stub/replacement strategy | No | Yes | `[]` | `[{name:"__min",stubRequired:true}]` |
| `flags` | FlagCatalog | Categorized compiler/linker/assembler options | No | Yes | — | `{compile:[…],link:[…]}` |
| `toolchain` | ToolchainDescriptor | Executables, extensions, invocation shapes, env vars | No | Yes | — | `{compiler:"ctc",linker:"ltc",obj:".o",exe:".elf"}` |
| `includeSearch` | IncludeSearchPolicy | Ordered include-search algorithm | No | Yes | — | `{order:["CurrentDir","IncludeDir","EnvPath","SystemDefault"]}` |
| `capabilities` | map<string,bool> | Known/unknown feature flags (from `missing_information.md`) | No | Yes | `{}` | `{"nameMangling":false}` |
| `languagePolicy` | LanguagePolicy | C/C++ standard, extension enable/disable | No | Yes | — | `{cStandard:"C17",extensions:true}` |

*(The nested `AbiModel`, `KeywordSpec`, `IntrinsicSpec`, `FlagCatalog`, `ToolchainDescriptor`, `IncludeSearchPolicy`, `LayoutRules` are value objects mirroring the KB JSON; they are data, never behavior.)*

### `LayoutRules` (value object — new in v1.1, AR-17)
Backed by `CompilerProfiles/<Compiler>/layout_rules.json`. It is **pure data**: it names a strategy and supplies that strategy's parameters. It contains **no code and no compiler name used as behavior**.

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `strategy` | string | Id of the registered layout strategy to apply | No | Yes | `"StandardCLayout"` | `"StandardCLayout"` |
| `structAlignment` | enum<MostRestrictiveMember, Fixed, Custom> | How a record's alignment is derived | No | Yes | `MostRestrictiveMember` | `"MostRestrictiveMember"` |
| `minStructAlignment` | uint | Floor on record alignment | Yes | No | `1` | `2` |
| `tailPadding` | enum<PadToAlignment, None> | Trailing padding policy | No | Yes | `PadToAlignment` | `"PadToAlignment"` |
| `bitFieldAllocationUnit` | enum<DeclaredType, Int, Byte> | Unit bit-fields are allocated from | No | Yes | `DeclaredType` | `"DeclaredType"` |
| `bitFieldStraddling` | enum<Allowed, Forbidden> | May a bit-field cross an allocation-unit boundary? | No | Yes | `Forbidden` | `"Forbidden"` |
| `bitFieldZeroWidthBehavior` | enum<AlignToNextUnit, Ignore> | Meaning of a zero-width bit-field | No | Yes | `AlignToNextUnit` | `"AlignToNextUnit"` |
| `bitFieldOrder` | enum<LsbFirst, MsbFirst> | Bit ordering within the unit | No | Yes | `LsbFirst` | `"LsbFirst"` |
| `packingSemantics` | enum<ReduceAlignmentOnly, ReduceAlignmentAndPadding> | What a pack/packed directive does | No | Yes | `ReduceAlignmentAndPadding` | `"ReduceAlignmentAndPadding"` |
| `emptyRecordSize` | uint | Size of an empty struct (C vs C++ differ) | No | Yes | `0` | `0` |
| `unionAlignment` | enum<MostRestrictiveMember, Fixed> | Union alignment derivation | No | Yes | `MostRestrictiveMember` | `"MostRestrictiveMember"` |
| `strategyParameters` | map<string,JsonValue> | Extra parameters a specific strategy needs | Yes | No | `{}` | `{"halfwordPacking":true}` |

### The three-way separation (normative — this is what AR-17 fixes)
| Layer | What it is | Contains | Owns |
|---|---|---|---|
| **CompilerProfile** | **Data.** The compiler's declared facts. | `abi` (sizes/alignment) **+ `layoutRules`** (which strategy + its parameters) | Compiler Profile Provider |
| **Compiler Layout Rules** | **Strategy.** A registered, pluggable algorithm (`ILayoutStrategy`) that *interprets* `layoutRules` + `abi` to compute offsets/padding/bit-field placement. Ships in the **compiler plugin** (or the built-in `StandardCLayout` for conforming compilers). | Algorithm only — no project data | Plugin Host / compiler plugin |
| **Semantic Resolver** | **Compiler-independent consumer.** Calls the injected `ILayoutStrategy`; never contains layout rules or `if (compiler == …)`. | Type interning, symbol binding — **no layout algorithm** | Semantic Resolver |

The Semantic Resolver **must not** compute offsets itself. It resolves member types, then delegates:
`layout = ILayoutStrategy.ComputeLayout(recordShape, profile.abi, profile.layoutRules)`
and stores the *result* (neutral `offsetBytes`/`offsetBits`/padding) on `Struct`/`Union`. Adding a compiler with exotic layout means shipping a strategy in **its plugin** — the core never changes (Open/Closed preserved).

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| BuildConfiguration | **One-to-Many** | One profile is used by many build configs. |
| TranslationUnit | **One-to-Many** | Many TUs compile under one profile. |
| Type | **One-to-Many** (informative) | Types derive size/align **facts** from the profile ABI, but do not embed the profile. |

## Producers
Compiler Profile Provider (from the KB). Authored by compiler-plugin/KB authors offline; never written by domain modules at runtime.

## Consumers
Preprocessor, Lexer, Parser (extension classification), Semantic Resolver (ABI), Interface Analyzer (type facts), Stub/Driver/Skeleton Generators, Build Orchestrator, Coverage Engine, Compiler Detector. **Not** consumed by: Project Database internals, Test Executor, Report Engine, AI Advisor.

## Serialization
Canonical JSON (the KB files). Served as an **immutable** in-memory view; consumers may cache the reference safely.

## Persistence
Managed by the Compiler Profile Provider as versioned KB data, external to the mutable Project Database. A BuildConfiguration pins a specific `id` for reproducibility.

## Validation rules
- Schema-valid against the KB schema; every `intrinsic.stubRequired=true` has a `replacementStrategy`; every flag has a category.
- **(v1.1)** `layoutRules.strategy` must name a strategy registered with the Plugin Host at load time; if it does not resolve, the Compiler Profile Provider raises a `Profile` `Diagnostic` of severity `Fatal` (the profile is unusable — layout would be guessed, which is never acceptable).
- **(v1.1)** `layoutRules` is **data only**: it may not contain code, and its values are neutral enums/numbers — never a compiler name used as a behavioral switch.
- **Immutable** once published; a change is a new `version` and a new `id`.
- Unknown facts must be represented as `capabilities` gaps, never guessed defaults.
- This is the **only** entity allowed to name a compiler; a CI test forbids compiler names elsewhere in the IDM.
