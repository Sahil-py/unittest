# Entity: Macro

## Purpose
A preprocessor macro definition (object-like or function-like), including profile-seeded predefined macros. Captured so that conditional compilation is explainable, macro-driven constants are visible to test authoring, and macro expansions can be traced in reports. The macro's *value semantics* are neutral; the *seed set* origin (predefined vs user vs source) is recorded.

## Owner module
**Preprocessor**.

## Lifecycle
`Defined` (predefined/seed, command-line, or source `#define`) → `Active` within scope → possibly `Undefined` (`#undef`) → recorded per TU. Predefined seed macros come from `CompilerProfile.predefinedMacros`.

## Unique identifier
`id` = `"macro:<scope>/<name>"`. Example: `"macro:util.c/MAX"` or `"macro:<predefined>/__STDC_VERSION__"`.

## Fields
> Plus common envelope fields.

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `name` | string | Macro name | No | Yes | — | `"MAX"` |
| `isFunctionLike` | bool | Takes parameters | No | Yes | `false` | `true` |
| `parameters` | list<string> | Parameter names (function-like) | Yes | No | `[]` | `["a","b"]` |
| `isVariadic` | bool | Has `...` | No | Yes | `false` | `false` |
| `body` | string | Replacement text (as written) | Yes | No | null | `"((a)>(b)?(a):(b))"` |
| `origin` | enum<Predefined, CommandLine, Source, Builtin> | Where it was defined | No | Yes | — | `"Source"` |
| `definitionSpan` | SourceSpan | Definition location (source macros) | Yes | No | null | `{…}` |
| `owningTU` | Ref<TranslationUnit> | TU scope (for source macros) | Yes | No | null | `"tu:src/util.c@default"` |
| `expandsToConstant` | JsonValue | Neutral constant value if it is a simple constant | Yes | No | null | `100` |

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| TranslationUnit | **Many-to-One** | Source macros scoped to a TU. |
| CompilerProfile | **informative** | Predefined macros originate from the profile seed set. |
| Reference | **One-to-Many** | Macro use-sites (expansion trace). |

## Producers / Consumers
Preprocessor produces (seeding predefined from the profile). Reports/AI explain conditional compilation; test authoring surfaces macro constants; incremental engine treats macro changes as TU-dirtying.

## Serialization / Persistence
Canonical JSON. Predefined macros may be stored once and referenced by many TUs. Project Database, revision-scoped.

## Validation rules
- `parameters` present iff `isFunctionLike`.
- `origin=Predefined` ⇒ value came from `CompilerProfile.predefinedMacros`; stored neutrally (no compiler code path).
- `owningTU` null for `Predefined`/`CommandLine`/`Builtin`.
