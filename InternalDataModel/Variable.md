# Entity: Variable

## Purpose
A data object: global, file-static, function-static, or local. Variables are the **input/output surface** of a unit under test alongside parameters — globals a function reads are inputs; globals it writes are expected outputs. Placement flavor (memory space, section, core association) is neutral `metadata` from the profile.

## Owner module
**Semantic Resolver**.

## Lifecycle
`Declared` → `Defined` → `Bound` (reads/writes linked via `Reference`) → immutable per revision.

## Unique identifier
`id` = `"var:<scope>/<name>"`. Example: `"var:util.c/g_counter"`.

## Fields
> Plus common envelope fields. Backed by a `Symbol` (`symbolRef`).

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `symbolRef` | Ref<Symbol> | Backing symbol (identity/linkage) | No | Yes | — | `"sym:util.c/g_counter"` |
| `name` | string | Variable name | No | Yes | — | `"g_counter"` |
| `type` | Ref<Type> | Declared type | No | Yes | — | `"type:prim:int:32:signed"` |
| `variableKind` | enum<Global, FileStatic, FunctionStatic, Local, ThreadLocal> | Storage category | No | Yes | — | `"Global"` |
| `isConst` | bool | Read-only object | No | Yes | `false` | `false` |
| `isVolatile` | bool | Volatile-qualified | No | Yes | `false` | `true` |
| `initialValue` | JsonValue | Neutral literal initializer, if any | Yes | No | null | `0` |
| `hasInitializer` | bool | Whether initialized at definition | No | Yes | `false` | `true` |
| `absoluteAddress` | uint | Fixed address if placed absolutely (neutral) | Yes | No | null | `8192` |
| `owningFunction` | Ref<Function> | Enclosing function for locals/static-locals | Yes | No | null | `"fn:util.c/checksum"` |
| `definitionSpan` | SourceSpan | Definition site | Yes | No | null | `{…}` |
| `isTestSurface` | bool | Flagged as a UUT input/output global | No | Yes | `false` | `true` |

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| Type | **Many-to-One** | A variable has one type. |
| Symbol | **One-to-One** | Identity/linkage. |
| Function (owning) | **Many-to-One** | Locals/static-locals belong to a function. |
| Reference | **One-to-Many** | Read/write/address-of use-sites. |
| TestEnvironment | **Many-to-Many** | Global inputs/outputs bound into environments. |

## Producers / Consumers
Semantic Resolver produces. Interface Analyzer classifies globals as inputs/outputs (via `Reference` read/write); Driver/Stub Generators set/observe globals; Reports show global expected/actual.

## Serialization / Persistence
Canonical JSON, Project Database, revision-scoped. Locals may be summarized (not every block temporary needs an entity) — the model keeps locals that are test-relevant.

## Validation rules
- `variableKind=Local|FunctionStatic` ⇒ `owningFunction` set.
- `absoluteAddress` present only for absolutely-placed globals; neutral integer, not a compiler directive.
- `isConst` const globals are inputs only (never expected outputs).
- `type` must resolve within the revision.
