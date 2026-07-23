# Entity: Typedef (Type subtype)

## Purpose
A named alias for an underlying type. Preserved as its own entity (rather than collapsed) so signatures and reports can show the author's intended name (e.g. `size_t`, `Ifx_CTRLA`) while analysis still resolves to the canonical underlying type.

## Owner module
**Semantic Resolver**.

## Unique identifier
`id` = `"typedef:<scope>/<name>"`. Example: `"typedef:inc/types.h/size_t"`.

## Fields
> Inherits `Type` common fields, `typeKind = Typedef`. Adds:

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `name` | string | Alias name | No | Yes | — | `"size_t"` |
| `underlyingType` | Ref<Type> | The aliased type | No | Yes | — | `"type:prim:uint:32"` |
| `canonicalType` | Ref<Type> | Fully-resolved type after chasing all aliases | No | Yes | — | `"type:prim:uint:32"` |
| `definitionSpan` | SourceSpan | Where defined | Yes | No | null | `{…}` |

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| Type (underlying/canonical) | **Many-to-One** | Points at the aliased and fully-resolved types. |
| Variable/Parameter/Field/Function | **One-to-Many** | Widely referenced by alias. |

## Producers / Consumers
Semantic Resolver produces (resolving alias chains to `canonicalType`). Reports/AI show `name`; generators operate on `canonicalType` for layout/marshaling; Interface Analyzer dedups via `canonicalType`.

## Serialization / Persistence
As `Type`.

## Validation rules
- Alias chains must terminate at a non-typedef `canonicalType` (no cycles).
- `sizeBytes`/`alignBytes` mirror `canonicalType`.
- A typedef never changes ABI facts — it is purely a naming layer.
