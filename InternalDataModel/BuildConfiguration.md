# Entity: BuildConfiguration

> **Version:** 1.1
> **Modified because:** Accepted Finding **AR-21 — Per Translation Unit Build Configuration**
> **Reason:** v1.0 held `includeDirs`/`defines` at project scope only. Real builds (Make, CMake, `compile_commands.json`, TASKING/Eclipse projects) compile the *same file* with *different* defines and include paths across targets, and per-file overrides are the norm. A project-scoped-only model parses files under the wrong macro environment — a silent-correctness failure at the first pipeline stage.
> **Backward Compatibility:** **Additive and fully backward compatible.** The v1.0 fields (`includeDirs`, `defines`, `undefines`, `capabilities`, …) are **retained unchanged** and now serve as the **defaults** inherited by every TU. A new optional `compileCommands` list carries per-TU overrides. A v1.0 project (no `compileCommands`) behaves exactly as before. **MINOR** bump (1.0 → 1.1).
> **Migration Notes:** See [MigrationNotes.md](../MigrationNotes.md#ar-21--per-translation-unit-build-configuration). No data migration required; absent `compileCommands` ⇒ every TU inherits the config-level defaults.

---

## Purpose
Neutral, declarative build **intent** for a project variant: default include directories, macro defines, capability requests (debug level, optimization, inlining, coverage), the pinned `CompilerProfile`, **and — as of v1.1 — the per-translation-unit compile commands that override those defaults.** It expresses *what* is wanted in compiler-agnostic terms; the Toolchain Adapter translates it to concrete flags. This is how the same project can be built for host testing and for the real target, and how a heterogeneous real-world build is represented faithfully.

## Owner module
**Project Scanner / Compiler Detector** produce candidates; **Project Database** persists; the user/UI may edit.

## Lifecycle
`Detected/Drafted` → `Confirmed` (profile pinned) → `Active` (selected on the Project) → superseded when edited (new revision).

## Unique identifier
`id` = `"bcfg:<project-slug>/<name>"`. Example: `"bcfg:ivi/default"`.

## Fields
> Plus common envelope fields.

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `name` | string | Config name | No | Yes | — | `"default"` |
| `profileRef` | Ref<CompilerProfile> | Pinned compiler profile | No | Yes | — | `"profile:tasking/10.2r1/tc1.8"` |
| `includeDirs` | list<string> | **Default** include search directories (inherited by TUs) | No | Yes | `[]` | `["inc/","../shared/inc/"]` |
| `defines` | map<string,string> | **Default** macro defines (inherited by TUs) | No | Yes | `{}` | `{"UNIT_TEST":"1"}` |
| `undefines` | list<string> | **Default** macros to undefine | Yes | No | `[]` | `["NDEBUG"]` |
| `capabilities` | BuildCapabilities | Neutral intent (see below) | No | Yes | — | `{debug:"full",optimize:"none",…}` |
| `targetKind` | enum<Host, Simulator, Hardware, Remote> | Intended execution target class | No | Yes | `Host` | `"Host"` |
| `sourceGlobs` | list<string> | Include/exclude patterns | Yes | No | `[]` | `["src/**/*.c"]` |
| `harvestedFrom` | enum<Manual, Makefile, CMake, CompileCommandsJson, Eclipse, TaskingProject, Sln, Other> | Provenance of the config *(v1.1: added `CMake`, `CompileCommandsJson`, `TaskingProject`)* | Yes | No | `Manual` | `"CompileCommandsJson"` |
| **`compileCommands`** | **list<CompileCommand>** | **(v1.1)** Per-TU overrides; empty ⇒ all TUs inherit defaults | **Yes** | **No** | **`[]`** | `[{…}]` |
| **`resolutionPolicy`** | **enum<InheritAndOverride, ExplicitOnly>** | **(v1.1)** How a TU's effective settings are derived (see §Resolution) | **No** | **Yes** | **`InheritAndOverride`** | `"InheritAndOverride"` |

`BuildCapabilities` (value object, neutral, **unchanged from v1.0**): `{ debug: enum<none,line,full>, optimize: enum<none,size,speed,default>, inlining: enum<on,off>, coverage: list<enum<statement,branch,mcdc,function,call>>, extraNeutralOptions: map<string,string> }`. **No raw compiler flags** — flags are produced by the Toolchain Adapter from capabilities + the profile.

### `CompileCommand` (value object — new in v1.1)
The neutral, compiler-independent representation of "how this one file is compiled". It is the faithful target for Make, CMake, `compile_commands.json`, TASKING/Eclipse projects, and future formats.

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `file` | Ref<File> | The source file this command compiles | No | Yes | — | `"file:src/driver.c"` |
| `variantKey` | string | Distinguishes multiple commands for the **same** file (multi-target builds) | No | Yes | `"default"` | `"variantA"` |
| `includeDirs` | list<string> | Ordered include dirs for **this** file | Yes | No | null (inherit) | `["inc/","variantA/inc/"]` |
| `defines` | map<string,string> | Defines for **this** file | Yes | No | null (inherit) | `{"VARIANT":"A"}` |
| `undefines` | list<string> | Undefines for **this** file | Yes | No | null (inherit) | `[]` |
| `capabilityOverrides` | BuildCapabilities | Per-file capability overrides (partial) | Yes | No | null (inherit) | `{optimize:"none"}` |
| `workingDirectory` | string | Directory the command is relative to (CMake `directory`) | Yes | No | null | `"build/"` |
| `languageOverride` | enum<C, Cpp, Assembly> | Force a language for this file | Yes | No | null | `"C"` |
| `excluded` | bool | File is present but not compiled in this config | No | Yes | `false` | `false` |
| `originHash` | Hash | Hash of the harvested native command (provenance/incremental key) | Yes | No | null | `"sha256:5e11…"` |

**Compiler independence is preserved:** a `CompileCommand` stores *neutral* includes/defines/capabilities — **never a raw flag string**. The importer's job (a compiler plugin / Toolchain Adapter concern) is to *parse* a native command line (`-DVARIANT=A -Iinc`, `--define=…`, `-D`, `/D`) into these neutral fields. The IDM never sees compiler flag syntax. `originHash` retains provenance of the native command without storing its dialect.

## Resolution: effective settings for a TranslationUnit (normative)
Given a `TranslationUnit` for file *F* with variant *V*:

1. If `resolutionPolicy = InheritAndOverride` (default):
   `effective = configDefaults ⊕ matchingCompileCommand`
   where a **null** field in the `CompileCommand` **inherits** the config default, and a **non-null** field **replaces** it. `defines` merge key-wise (command wins on conflict); `includeDirs` **prepend** the command's list before the defaults (preserving search order semantics).
2. If `resolutionPolicy = ExplicitOnly`: a TU **must** have a matching `CompileCommand`; nothing is inherited. (Used for faithful `compile_commands.json` import where the DB is authoritative.)
3. If no `CompileCommand` matches *F*, the TU inherits the config defaults entirely (this is the v1.0 behavior, preserved).

The resolved result is materialized on the TU as `TranslationUnit.effectiveDefines` / `effectiveIncludeDirs` (see `TranslationUnit.md`), so downstream stages never re-derive it.

## Mapping real build systems (informative — proves faithfulness without new concepts)
| Source | Maps to |
|---|---|
| **compile_commands.json** | One `CompileCommand` per entry; `directory`→`workingDirectory`, `file`→`file`, the `arguments`/`command` string is parsed into neutral `defines`/`includeDirs`/`capabilityOverrides`; `originHash` = hash of the raw entry. |
| **CMake** | Emits `compile_commands.json` → as above. Per-target `target_compile_definitions` naturally become per-file defines. |
| **Makefile** | Harvested (dry-run/`make -n` or build interception); each compile line → one `CompileCommand`; per-file `CFLAGS` overrides land in that command. |
| **TASKING / Eclipse project** | Project-level settings → config defaults; per-file/per-folder property overrides → `CompileCommand`s. |
| **Multi-target (same file, different flags)** | Multiple `CompileCommand`s for the same `file` with distinct `variantKey`; each yields a distinct `TranslationUnit` (`tu:<path>@<config>#<variantKey>`). |
| **Future formats (IAR .ewp, Keil .uvprojx, GHS)** | The importing compiler plugin parses the native format and emits neutral `CompileCommand`s — **no IDM change required**. This is the extension point that keeps AR-21 solved for compilers not yet supported. |

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| Project | **Many-to-One** | Many configs per project. |
| CompilerProfile | **Many-to-One** | Each config pins one profile. |
| TranslationUnit | **One-to-Many** | TUs are compiled under a config. |
| File | **One-to-Many** (via `CompileCommand`) | **(v1.1)** A config carries per-file commands. |
| Diagnostic | **One-to-Many** | **(v1.1)** Configuration diagnostics (e.g. unparsable native command) attach here. |

## Producers
Project Scanner (harvest evidence + emit `CompileCommand`s), Compiler Detector (suggest profile), compiler plugins (parse native command lines into neutral fields), user/UI (edit).

## Consumers
Preprocessor & Parser (**effective** defines/includes per TU), Build Orchestrator (capabilities → flags), Coverage Engine (coverage capability), incremental engine (config- and command-change invalidation via `originHash`).

## Serialization
Canonical JSON. Stores **capabilities and neutral includes/defines, not flags**.

## Persistence
Project Database, revision-scoped.

## Validation rules
- `profileRef` must resolve to a validated `CompilerProfile`.
- `capabilities.coverage` values must be supported by some registered coverage provider (else a warning `Diagnostic`).
- **No field may contain a raw compiler flag string** — including inside `CompileCommand`. Native command lines are parsed at import; only neutral fields are stored. (Enforced by lint; violations raise a `Configuration` `Diagnostic`.)
- **(v1.1)** `(file, variantKey)` must be unique across `compileCommands`.
- **(v1.1)** `harvestedFrom` is **descriptive provenance only** — it records which *build-system format* the config was imported from (extending the v1.0 precedent of `Eclipse`/`Sln`/`Makefile`). **No module may branch on it to change compiler or parsing behavior.** Compiler semantics come exclusively from `profileRef`. (Enforced by the metadata/name-usage lint; a violation is a `Configuration` `Diagnostic`.)
- **(v1.1)** `resolutionPolicy = ExplicitOnly` ⇒ every non-excluded source `File` in scope must have a matching `CompileCommand`; otherwise a `Configuration` `Diagnostic` of severity `Error` is raised.
- **(v1.1)** A `CompileCommand` whose `file` does not resolve raises a `Configuration` `Diagnostic`.
