# Entity: Enum (Type subtype)

## Purpose
An enumeration type and its named constants. Its underlying integer type is resolved from the profile (some compilers pick the smallest fitting integer; others use `int`). Generators use the constant set to produce meaningful equivalence-class and boundary test values.

## Owner module
**Semantic Resolver**.

## Unique identifier
`id` = `"enum:<scope>/<tag-or-anon-hash>"`. Example: `"enum:inc/state.h/State"`.

## Fields
> Inherits `Type` common fields, `typeKind = Enum`. Adds:

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `tag` | string | Enum tag (empty if anonymous) | Yes | No | null | `"State"` |
| `underlyingType` | Ref<Type> | Resolved integer base (from ABI/profile) | No | Yes | — | `"type:prim:int:32:signed"` |
| `constants` | list<EnumConstant> | Ordered named constants | No | Yes | `[]` | `[…]` |
| `isScoped` | bool | C++ scoped enum (`enum class`) | No | Yes | `false` | `false` |
| `definitionSpan` | SourceSpan | Where defined | Yes | No | null | `{…}` |

**EnumConstant** (value object): `{ name:string, value:decimal, span:SourceSpan }`.

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| EnumConstant | **One-to-Many** (composition) | Enum owns its constants. |
| Type (underlying) | **Many-to-One** | Resolved integer base. |
| Variable/Parameter/Field | **One-to-Many** | Enum-typed data. |

## Producers / Consumers
Semantic Resolver produces (choosing `underlyingType` per profile policy). Skeleton/Driver Generators enumerate `constants` for partition testing; Reports render symbolic names for actual/expected values.

## Serialization / Persistence
As `Type`; constants embedded.

## Validation rules
- `underlyingType` must be an integer `PrimitiveType`; its choice reflects the profile's enum policy (e.g. smallest-fitting vs always-int) — the policy lives in the profile, the *result* is neutral here.
- Constant `value`s must fit `underlyingType` range.
- Duplicate constant names within one enum are invalid.
