# Entity: ArrayType (Type subtype)

## Purpose
A fixed-length or variable-length array of an element type. Size (when fixed) is `elementCount * element.sizeBytes` with element alignment; VLAs mark `isVariable`.

## Owner module
**Semantic Resolver**.

## Unique identifier
`id` = `"type:arr(<element-id>x<count|var>)"`. Example: `"type:arr(type:prim:int:32:signedx10)"`.

## Fields
> Inherits `Type` common fields, `typeKind = Array`. Adds:

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `element` | Ref<Type> | Element type | No | Yes | — | `"type:prim:int:32:signed"` |
| `elementCount` | uint | Number of elements (fixed arrays) | Yes | No | null | `10` |
| `isVariable` | bool | Variable-length array | No | Yes | `false` | `false` |
| `countExpression` | Ref<Expression> | Size expression for VLA/const-expr sizing | Yes | No | null | `"expr:util.c#40"` |
| `isFlexible` | bool | Flexible array member (trailing `[]`) | No | Yes | `false` | `false` |

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| Type (element) | **Many-to-One** | Many arrays of the same element. |
| Expression (count) | **Many-to-One** | Optional VLA size expression. |
| Variable/Parameter/Field | **One-to-Many** | Used broadly. |

## Producers / Consumers
Semantic Resolver produces. Generators use `elementCount`/`element` to allocate and initialize test buffers and to compare arrays element-wise. Interface Analyzer treats array parameters as pointers-with-length for direction analysis.

## Serialization / Persistence
As `Type`.

## Validation rules
- Exactly one of `elementCount` (fixed) or `isVariable=true` (VLA) or `isFlexible=true`.
- `sizeBytes` null when `isVariable` or `isFlexible`.
- `countExpression` present only when `isVariable` or a const-expr count was used.
