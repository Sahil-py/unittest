# Entity: Parameter

## Purpose
A single formal parameter of a function: name, type, position, and inferred **direction** (in/out/inout). Direction is the key fact generators use to decide which parameters to *supply* (inputs) versus *observe* (outputs, via non-const pointers). A value object owned by its `Function`, but referenced widely enough to be a first-class entity.

## Owner module
**Semantic Resolver** (direction inference; user-overridable).

## Lifecycle
`Parsed` → `Resolved` (type + direction) → immutable per revision; direction may be overridden by the user (override stored, keeping determinism).

## Unique identifier
`id` = `"param:<function-id>#<index>"`. Example: `"param:fn:util.c/checksum#0"`.

## Fields
> Plus common envelope fields.

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `function` | Ref<Function> | Owning function | No | Yes | — | `"fn:util.c/checksum"` |
| `name` | string | Parameter name (may be empty in prototypes) | Yes | No | null | `"data"` |
| `type` | Ref<Type> | Parameter type | No | Yes | — | `"type:ptr(type:prim:char:8:signed)"` |
| `index` | uint | Zero-based position | No | Yes | — | `0` |
| `direction` | enum<In, Out, InOut, Unknown> | Inferred data direction | No | Yes | `In` | `"In"` |
| `directionSource` | enum<Inferred, UserOverride, ProfileHint> | Where direction came from | No | Yes | `Inferred` | `"Inferred"` |
| `isVariadicTail` | bool | Represents the `...` tail | No | Yes | `false` | `false` |
| `defaultValueHint` | JsonValue | Optional neutral default for test authoring | Yes | No | null | `null` |
| `span` | SourceSpan | Declaration location | Yes | No | null | `{…}` |

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| Function | **Many-to-One** | Parameters belong to one function. |
| Type | **Many-to-One** | Each parameter has one type. |
| TestCase input slots | **One-to-Many** | Supplied per test case. |

## Producers / Consumers
Semantic Resolver produces (direction: value/`const*` ⇒ In; non-const pointer/array ⇒ Out/InOut; user override respected). Interface Analyzer aggregates into the interface; Driver/Skeleton Generators create input slots (In/InOut) and expected slots (Out/InOut).

## Serialization / Persistence
Embedded within the `Function` for storage but assigned a stable `id` for cross-reference (test slots point to it). Project Database, revision-scoped.

## Validation rules
- `index` contiguous from 0 within a function; `isVariadicTail` only on the last.
- `direction=Out|InOut` requires a pointer/array/reference type (a scalar-by-value cannot be an output).
- `directionSource=UserOverride` overrides inference but is persisted so results stay reproducible.
