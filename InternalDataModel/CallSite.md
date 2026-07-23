# Entity: CallSite

## Purpose
A concrete call location: caller function, callee (resolved symbol or an indirect function-pointer target), argument expressions, and call-site span. CallSites aggregate into the **call graph** (caller→callee edges) that the Interface Analyzer walks to compute the stub boundary. (Equivalent to the architecture's `CallEdge`, with per-site fidelity.)

## Owner module
**Semantic Resolver**.

## Lifecycle
`Parsed` → `Resolved` (callee bound or flagged indirect) → contributes to call graph → immutable per revision.

## Unique identifier
`id` = `"call:<file>#<line>:<col>"`. Example: `"call:util.c#15:9"`.

## Fields
> Plus common envelope fields.

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `caller` | Ref<Function> | Function containing the call | No | Yes | — | `"fn:util.c/checksum"` |
| `callee` | Ref<Symbol> | Resolved callee symbol (if direct) | Yes | No | null | `"sym:lib/crc32"` |
| `calleeFunction` | Ref<Function> | Resolved callee function (if in project) | Yes | No | null | `"fn:crc.c/crc32"` |
| `isIndirect` | bool | Call through a function pointer | No | Yes | `false` | `false` |
| `functionPointerType` | Ref<FunctionPointerType> | Signature for indirect calls | Yes | No | null | `"type:fnptr(void;int)"` |
| `arguments` | list<Ref<Expression>> | Argument expressions | Yes | No | `[]` | `["expr:util.c#15:16"]` |
| `span` | SourceSpan | Call location | No | Yes | — | `{…}` |
| `isIntrinsic` | bool | Callee is a compiler intrinsic (neutral flag) | No | Yes | `false` | `false` |
| `resolutionStatus` | enum<Resolved, ExternalUndefined, Indirect, Intrinsic, Unresolved> | How the callee was bound | No | Yes | — | `"ExternalUndefined"` |

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| Function (caller) | **Many-to-One** | Many calls per caller. |
| Function/Symbol (callee) | **Many-to-One** | Many sites may call the same callee. |
| Expression (arguments) | **One-to-Many** | Argument expressions. |
| FunctionPointerType | **Many-to-One** | For indirect calls. |
| Dependency | **One-to-Many** | Undefined/indirect/intrinsic callees seed dependencies/stubs. |

## Producers / Consumers
Semantic Resolver produces. Interface Analyzer walks CallSites to build the call-graph slice and the stub set; Stub Generator handles indirect/external/intrinsic callees; Reports render call trees.

## Serialization / Persistence
Canonical JSON. The aggregated call graph is a derived view over all CallSites. Project Database, revision-scoped.

## Validation rules
- `isIndirect=true` ⇒ `functionPointerType` set and `callee`/`calleeFunction` null.
- `isIntrinsic=true` ⇒ `resolutionStatus=Intrinsic` (recognized via profile, stored neutrally).
- Exactly one of {`calleeFunction` set, `callee` external, indirect, intrinsic, unresolved} consistent with `resolutionStatus`.
