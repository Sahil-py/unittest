# Entity: PrimitiveType (Type subtype)

## Purpose
A built-in scalar type: the integer family, floating family, `bool`, `char`, `void`, and neutral slots for compiler-extension scalars (half-float, fixed-point, packed) whose *properties* come from the profile but whose *identity* stays neutral. Carries the semantic category so generators/analysis can reason about it without knowing the compiler.

## Owner module
**Semantic Resolver**.

## Lifecycle
Inherited from `Type`. Primitive sizes/signedness come from `CompilerProfile.abi` at resolve time.

## Unique identifier
`id` = `"type:prim:<category>[:<width>][:signed|unsigned]"`. Example: `"type:prim:int:32:signed"`.

## Fields
> Inherits all `Type` common fields, with `typeKind = Primitive`. Adds:

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `category` | enum<Void, Bool, Char, SignedInt, UnsignedInt, Float, FixedPoint, Packed, HalfFloat, Complex, Imaginary, Other> | Neutral semantic class | No | Yes | — | `"SignedInt"` |
| `widthBits` | uint | Value width in bits (from ABI) | Yes | No | null | `32` |
| `isSigned` | bool | Signedness where applicable | Yes | No | null | `true` |
| `minValue` | decimal | Representable minimum (informative) | Yes | No | null | `-2147483648` |
| `maxValue` | decimal | Representable maximum (informative) | Yes | No | null | `2147483647` |
| `laneCount` | uint | For packed/SIMD scalars, number of lanes | Yes | No | null | `4` |
| `laneCategory` | enum (same as category) | For packed types, the lane element class | Yes | No | null | `"SignedInt"` |

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| Type (base) | **is-a** | Specializes `Type`. |
| Variable/Parameter/Field | **One-to-Many** | Widely used. |

## Producers / Consumers / Serialization / Persistence
As `Type`. Category-based reasoning (e.g. "this is a signed 32-bit int") lets generators pick correct test-value boundaries without any compiler knowledge — boundaries come from `min/maxValue` which came from the profile ABI.

## Validation rules
- `widthBits`/`isSigned` required for integer/float categories; null for `Void`.
- `laneCount`/`laneCategory` present iff `category = Packed`.
- `category` is neutral — never a compiler-specific type name (the profile maps `__fract` → `FixedPoint`, `__packb` → `Packed`, etc.).
