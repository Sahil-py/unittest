# Entity: FunctionPointerType (Type subtype)

## Purpose
A pointer to a function signature (return type + parameter types + variadic flag). Essential for stubbing indirect calls and for driver-side callback injection. Any compiler-specific calling-convention flavor (e.g. a stack-based convention) is a neutral tag in `callConventionTag`, resolved from the profile.

## Owner module
**Semantic Resolver**.

## Unique identifier
`id` = `"type:fnptr(<ret>;<p1,p2,…>[;variadic])"`. Example: `"type:fnptr(void;int)"`.

## Fields
> Inherits `Type` common fields, `typeKind = FunctionPointer`. Adds:

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `returnType` | Ref<Type> | Return type | No | Yes | — | `"type:prim:void"` |
| `parameterTypes` | list<Ref<Type>> | Ordered parameter types | No | Yes | `[]` | `["type:prim:int:32:signed"]` |
| `isVariadic` | bool | Has `...` | No | Yes | `false` | `false` |
| `callConventionTag` | string | Neutral calling-convention tag (profile-mapped) | Yes | No | `"default"` | `"stackparm"` |
| `pointerSizeBytes` | uint | ABI pointer size for this fn-ptr | No | Yes | — | `4` |

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| Type (return, params) | **Many-to-One** each | Composed of other types. |
| Variable/Parameter/Field | **One-to-Many** | Callback slots, indirect-call targets. |
| CallSite | **One-to-Many** | Indirect calls target a fn-ptr type. |
| Stub | **One-to-Many** | Indirect deps are stubbed against this signature. |

## Producers / Consumers
Semantic Resolver produces. Stub Generator emits function-pointer-shaped stubs; Driver Generator injects callbacks; Interface Analyzer flags indirect calls for pointer-based stubbing.

## Serialization / Persistence
As `Type`.

## Validation rules
- `returnType` required (may be `void`).
- `callConventionTag` is a neutral string; its meaning is defined by the profile, and it must **not** be a compiler keyword used as behavior.
- If `isVariadic`, at least one fixed parameter must precede `...` per C rules.
