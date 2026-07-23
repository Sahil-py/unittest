# Entity: Type (abstract base)

## Purpose
The abstract base for every type in the model. It gives all types a common identity, a resolved size/alignment (facts sourced from `CompilerProfile.abi`, never the profile itself), and qualifier state. Concrete kinds are `PrimitiveType`, `PointerType`, `ArrayType`, `FunctionPointerType`, `Struct`, `Union`, `Enum`, and `Typedef`. A `Type` is **value-semantic and interned**: structurally-identical types share one record.

## Owner module
**Semantic Resolver** (produces resolved types from parser output using the profile ABI).

## Lifecycle
`Referenced` (a parser emits a type reference) → `Resolved` (kind + size/align computed) → `Interned` (deduplicated) → immutable. Re-resolved when the ABI (profile version) changes.

## Unique identifier
`id` = `"type:<canonical-structural-signature>"` — a stable hash of the structural form (kind + components + qualifiers), so identical types across TUs collapse to one id. Example: `"type:ptr(const:char)"`.

## Common type fields (inherited by every concrete type)
> Plus common envelope fields.

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `typeKind` | enum<Primitive, Pointer, Array, FunctionPointer, Struct, Union, Enum, Typedef> | Discriminator | No | Yes | — | `"Pointer"` |
| `sizeBytes` | uint | Resolved size (from ABI); may be 0 for `void`/incomplete | Yes | No | null | `4` |
| `alignBytes` | uint | Resolved alignment (from ABI) | Yes | No | null | `2` |
| `isComplete` | bool | Whether the type is fully defined | No | Yes | `true` | `true` |
| `qualifiers` | list<enum<const, volatile, restrict, atomic>> | Standard C qualifiers | Yes | No | `[]` | `["const"]` |
| `canonicalName` | string | Human-readable neutral spelling | No | Yes | — | `"const char *"` |
| `metadata` | map | Profile-derived placement/access facts (e.g. `{"space":"near"}`) — neutral values | Yes | No | `{}` | `{"space":"near"}` |

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| Variable / Parameter / Field / Function(return) | **One-to-Many** | One type is used by many typed things. |
| Type (component) | **Many-to-One / recursive** | Pointer→pointee, Array→element, etc. |
| CompilerProfile | **informative** | Size/align are *derived facts*; the profile is not embedded. |

## Producers
Semantic Resolver (only). Parsers emit *type references*; the resolver interns them.

## Consumers
Interface Analyzer (widths/directions), Stub/Driver Generators (marshaling & layout), Reports (signatures), AI (read-only). Coverage does not use types.

## Serialization
Canonical JSON with `typeKind` discriminator; components are `Ref<Type>`. Interning means the same `id` appears many times but is stored once.

## Persistence
Project Database, revision-scoped, interned per revision.

## Validation rules
- `typeKind` must match the concrete record shape.
- `sizeBytes`/`alignBytes` present iff `isComplete` (except `void`).
- No compiler name may appear in any field; only neutral ABI-derived numbers/values.
- Recursive component refs must terminate (no cyclic value types except via pointers/records).
