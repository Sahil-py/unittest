# Entity: Reference

## Purpose
A single **use-site** of a symbol: where and how a name is used (read, write, call, address-of, declaration). References power "find usages", read/write classification of globals (input vs output), impact analysis, and macro/expansion tracing. They are the fine-grained glue between `Symbol`s and source locations.

## Owner module
**Semantic Resolver**.

## Lifecycle
`Recorded` (during binding) → immutable per revision. Re-derived on TU re-parse; drives incremental impact (`ImpactOf`).

## Unique identifier
`id` = `"ref:<file>#<line>:<col>->{symbol}"`. Example: `"ref:util.c#15:16->sym:util.c/g_table"`.

## Fields
> Plus common envelope fields.

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `symbol` | Ref<Symbol> | The referenced symbol | No | Yes | — | `"sym:util.c/g_table"` |
| `useKind` | enum<Read, Write, ReadWrite, Call, AddressOf, Declaration, Definition, MacroExpansion, TypeUse> | How it is used | No | Yes | — | `"Read"` |
| `span` | SourceSpan | Location of the use | No | Yes | — | `{…}` |
| `enclosingFunction` | Ref<Function> | Function containing the use (if any) | Yes | No | null | `"fn:util.c/checksum"` |
| `enclosingTU` | Ref<TranslationUnit> | TU containing the use | No | Yes | — | `"tu:src/util.c@default"` |
| `throughAlias` | Ref<Symbol> | Alias/typedef the use went through | Yes | No | null | null |

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| Symbol | **Many-to-One** | Many references to one symbol. |
| Function (enclosing) | **Many-to-One** | Used inside a function. |
| TranslationUnit | **Many-to-One** | Located in a TU. |
| CallSite | **One-to-One** (for `Call`) | A call reference corresponds to a CallSite. |

## Producers / Consumers
Semantic Resolver produces. Interface Analyzer classifies global reads/writes (input/output) from References; incremental engine computes impact; Reports/AI provide find-usages and change-impact views.

## Serialization / Persistence
Canonical JSON, Project Database, revision-scoped. High-volume entity — stored compactly; may be indexed by `symbol` and by `file`.

## Validation rules
- `useKind=Write|ReadWrite` on a `const` variable is a diagnostic.
- `useKind=Call` references must correspond to a `CallSite`.
- `span.fileRef` must be within `enclosingTU`'s closure.
