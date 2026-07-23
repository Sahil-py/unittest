# Entity: TranslationUnit

> **Version:** 1.1
> **Modified because:** Accepted Findings **AR-21 — Per Translation Unit Build Configuration** and **AR-15 — Diagnostic Entity**
> **Reason:** (AR-21) A TU must record the *effective* compile settings it was actually built with — resolved from the config defaults plus its per-file `CompileCommand` — and a single file compiled under multiple variants must yield distinct TUs. (AR-15) `diagnostics: list<Ref<Diagnostic>>` referenced an entity that did not exist; it now resolves.
> **Backward Compatibility:** **Additive.** `effectiveDefines` is retained with the same name and meaning (it is now *resolved* rather than copied from the config). New optional fields `compileCommandRef`, `effectiveIncludeDirs`, `variantKey`. The `id` scheme is **extended, not changed**: the `#<variantKey>` suffix is **omitted** for the default variant, so every v1.0 id remains byte-identical. **MINOR** bump (1.0 → 1.1).
> **Migration Notes:** See [MigrationNotes.md](../MigrationNotes.md#ar-21--per-translation-unit-build-configuration). No data migration required for single-variant projects.

---

## Purpose
One compilable unit: a root source file plus its fully-resolved include closure and the effective macro environment **for the specific compile command that produced it**. It is the boundary of parsing and the granularity of incremental re-parse. It owns the symbols defined within it.

## Owner module
**Preprocessor/Parser** produce it; **Project Database** persists it.

## Lifecycle
`Assembled` (root + resolved compile command + include closure + defines) → `Preprocessed` → `Parsed` → `Resolved` → `Lowered` (symbols written to DB). On any input-hash change (file bytes, include set, **effective** defines, compile command, profile version) the TU is marked dirty and re-processed in isolation.

## Unique identifier
`id` = `"tu:<root-file-path>@<buildConfig>[#<variantKey>]"`.
- Default variant: `"tu:src/util.c@default"` — **identical to v1.0**.
- Non-default variant (v1.1): `"tu:src/driver.c@default#variantA"`.

A file compiled under two configs, or under two variants within one config, yields distinct TUs.

## Fields
> Plus common envelope fields.

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `rootFile` | Ref<File> | The TU's root source file | No | Yes | — | `"file:src/util.c"` |
| `buildConfig` | Ref<BuildConfiguration> | Config under which it is compiled | No | Yes | — | `"bcfg:ivi/default"` |
| **`compileCommandRef`** | **CompileCommandKey** | **(v1.1)** The `(file, variantKey)` command that produced this TU; null ⇒ inherited config defaults | **Yes** | **No** | **null** | `{file:"file:src/driver.c",variantKey:"variantA"}` |
| **`variantKey`** | **string** | **(v1.1)** Variant this TU represents | **No** | **Yes** | **`"default"`** | `"variantA"` |
| `profileRef` | Ref<CompilerProfile> | Compiler profile in effect | No | Yes | — | `"profile:tasking/10.2r1/tc1.8"` |
| `includeClosure` | list<Ref<File>> | All files pulled in (transitively) | No | Yes | `[]` | `["file:inc/util.h"]` |
| `effectiveDefines` | map<string,string> | **Resolved** macro defines active for this TU (config defaults ⊕ compile command ⊕ profile predefined) | No | Yes | `{}` | `{"VARIANT":"A","NDEBUG":"1"}` |
| **`effectiveIncludeDirs`** | **list<string>** | **(v1.1)** **Resolved**, ordered include search dirs for this TU | **No** | **Yes** | **`[]`** | `["variantA/inc/","inc/"]` |
| `definedSymbols` | list<Ref<Symbol>> | Symbols defined in this TU | No | Yes | `[]` | `["sym:util.c/checksum"]` |
| `macros` | list<Ref<Macro>> | Macros defined/visible in this TU | Yes | No | `[]` | `["macro:util.c/MAX"]` |
| `inputHash` | Hash | Combined hash of all inputs (incremental key) | No | Yes | — | `"sha256:aa1b…"` |
| `diagnostics` | list<Ref<Diagnostic>> | Parse/resolve diagnostics for this TU — **resolves to [Diagnostic](Diagnostic.md) as of v1.1** | Yes | No | `[]` | `["diag:tu:src/util.c@default#4f1a9c"]` |
| `status` | enum<Assembled, Parsed, Resolved, Lowered, Error> | Processing state | No | Yes | `Assembled` | `"Lowered"` |

`CompileCommandKey` (value object): `{ file: Ref<File>, variantKey: string }` — a stable key into `BuildConfiguration.compileCommands` (which embeds `CompileCommand` value objects, so no new entity is introduced).

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| Project | **Many-to-One** | A TU belongs to one project. |
| File | **Many-to-Many** | Root + closure; a header is shared by many TUs. |
| BuildConfiguration | **Many-to-One** | Compiled under one config… |
| CompileCommand (value object) | **Many-to-One** | **(v1.1)** …and, optionally, one per-file command within it. |
| CompilerProfile | **Many-to-One** | Uses one profile. |
| Symbol / Function / Variable / Type | **One-to-Many** | TU owns the symbols it defines. |
| Macro | **One-to-Many** | TU scopes visible macros. |
| **Diagnostic** | **One-to-Many** | **(v1.1)** TU owns its parse/resolve diagnostics. |

## Producers
Preprocessor (resolve compile command → effective defines/includes; build closure), Parser (structure), Semantic Resolver (symbols), lowering step (write to DB).

## Consumers
Interface Analyzer, Generators (via lowered symbols), incremental engine, Report Engine (per-TU diagnostics).

## Serialization
Canonical JSON; the AST is **not** part of the TU record (transient — see `Architecture/AST.md`). An optional serialized-AST blob may be cached in the Artifact Store keyed by `inputHash`.

## Persistence
Project Database, revision-scoped.

## Validation rules
- `rootFile.kind ∈ {CSource, CppSource}` (or as forced by `CompileCommand.languageOverride`).
- `inputHash` must cover rootFile + closure hashes + **`effectiveDefines` + `effectiveIncludeDirs`** + `profileRef` version (reproducibility, D1). **(v1.1: effective — not config-level — settings, so a variant change correctly invalidates only its own TU.)**
- Every `definedSymbols` entry's `SourceSpan.fileRef` must be within `includeClosure ∪ {rootFile}`.
- **(v1.1)** `(rootFile, buildConfig, variantKey)` must be unique.
- **(v1.1)** If `BuildConfiguration.resolutionPolicy = ExplicitOnly`, `compileCommandRef` must be non-null.
- **(v1.1)** `status = Error` ⇒ at least one `diagnostics` entry with `severity ∈ {Fatal, Error}`.
- **(v1.1)** All `diagnostics` refs must resolve (the universal Ref rule now holds — it could not in v1.0).
