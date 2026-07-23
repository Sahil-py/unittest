# Entity: PointerType (Type subtype)

## Purpose
A pointer to a pointee type (data or function). Pointer size/alignment come from the profile ABI (neutral numbers). Placement flavor (e.g. a memory-space qualifier) rides in `metadata` as neutral values. Direction inference for parameters uses whether the pointee is `const`.

## Owner module
**Semantic Resolver**.

## Unique identifier
`id` = `"type:ptr(<pointee-id>)[+quals]"`. Example: `"type:ptr(type:prim:char:8:signed)+const"`.

## Fields
> Inherits `Type` common fields, `typeKind = Pointer`. Adds:

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `pointee` | Ref<Type> | The pointed-to type (`void` for `void*`) | No | Yes | — | `"type:prim:char:8:signed"` |
| `isFunctionPointer` | bool | True if pointee is a function signature | No | Yes | `false` | `false` |
| `pointeeIsConst` | bool | Convenience: pointee has `const` | No | Yes | `false` | `true` |
| `addressSpace` | string | Neutral address-space tag (profile-mapped) | Yes | No | null | `"near"` |
| `is64BitSpecial` | bool | Neutral flag for oversized pointers (e.g. circular) | No | Yes | `false` | `false` |

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| Type (pointee) | **Many-to-One** | Many pointers to the same pointee. |
| Variable/Parameter/Field | **One-to-Many** | Used broadly. |
| FunctionPointerType | **specialization** | When `isFunctionPointer=true`, see that entity. |

## Producers / Consumers
Semantic Resolver produces. Interface Analyzer uses `pointeeIsConst` for in/out direction; Generators use pointer size for marshaling and to program out-parameters.

## Serialization / Persistence
As `Type`.

## Validation rules
- `pointee` required; `void*` uses the `void` primitive as pointee.
- `sizeBytes` = ABI pointer size (neutral number), independent of `addressSpace`.
- `addressSpace`, if present, is a neutral string mapped by the profile — never a compiler keyword literal used as behavior.
