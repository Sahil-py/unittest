# Entity: Struct (Type subtype)

> **Version:** 1.1
> **Modified because:** Accepted Finding **AR-17 — Compiler Layout Strategy**
> **Reason:** v1.0 stated layout was computed *by the Semantic Resolver* from `abi` + packing facts. Layout **rules** are compiler-specific algorithms, not just scalar parameters; hard-coding one rule set in the core would silently mis-lay-out structs for compilers with different bit-field/packing rules. Layout is now computed by a **profile-selected `ILayoutStrategy`**; the Resolver only *requests* and *stores* the result.
> **Backward Compatibility:** **No field changed.** The stored shape (`fields`, `offsetBytes`, `offsetBits`, `bitWidth`, `isPacked`, `packAlignment`) is **identical** to v1.0 — only *who computes it* changes. Profiles without `layoutRules` use `StandardCLayout`, reproducing v1.0 results byte-for-byte. **MINOR** bump.
> **Migration Notes:** See [MigrationNotes.md](../MigrationNotes.md#ar-17--compiler-layout-strategy). No data migration; re-resolution under an unchanged profile yields identical offsets.

---

## Purpose
A record type with ordered, non-overlapping fields. **Layout (offsets, padding, packing, bit-field placement) is computed by the profile-selected `ILayoutStrategy`** from `CompilerProfile.abi` + `CompilerProfile.layoutRules` + the packing pragmas/attributes recorded as neutral facts. The Semantic Resolver **delegates** this computation and stores the neutral result; it contains no layout algorithm. Critical for generators that construct/compare struct test values with the exact target layout.

## Owner module
**Semantic Resolver** (owns the entity and stores the result; **delegates layout computation to `ILayoutStrategy`** — see `CompilerProfile.md §LayoutRules`).

## Unique identifier
`id` = `"struct:<scope>/<tag-or-anon-hash>"`. Example: `"struct:inc/io.h/Ifx_CTRLA"`.

## Fields
> Inherits `Type` common fields, `typeKind = Struct`. Adds:

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `tag` | string | Struct tag (empty if anonymous) | Yes | No | null | `"Ifx_CTRLA"` |
| `fields` | list<Field> | Ordered fields (value objects, see below) | No | Yes | `[]` | `[…]` |
| `isPacked` | bool | Packing applied (neutral fact) | No | Yes | `false` | `true` |
| `packAlignment` | uint | Effective pack alignment if packed | Yes | No | null | `2` |
| `isComplete` | bool | Fully defined vs forward-declared | No | Yes | `true` | `true` |
| `hasBitfields` | bool | Contains bit-fields | No | Yes | `false` | `true` |
| `definitionSpan` | SourceSpan | Where defined | Yes | No | null | `{…}` |

**Field** (value object): `{ name:string, type:Ref<Type>, offsetBytes:uint, offsetBits:uint?, bitWidth:uint?, isBitfield:bool, alignBytes:uint, metadata:map }`. Offsets/padding are resolved from the ABI; `bitWidth`/`offsetBits` present for bit-fields; `metadata` may carry neutral access-width facts (e.g. from SFR bit-field qualifiers).

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| Field | **One-to-Many** (composition) | Struct owns its fields (embedded value objects). |
| Type (field types) | **Many-to-One** each | Fields reference other types (may recurse via pointers). |
| Variable/Parameter | **One-to-Many** | Struct-typed data. |
| Typedef | **One-to-Many** | Often aliased. |

## Producers / Consumers
Semantic Resolver produces the entity; **the `ILayoutStrategy` selected by `CompilerProfile.layoutRules` produces the layout** (offsets/padding/bit-field placement), which the Resolver stores unchanged. Stub/Driver Generators construct/compare struct values member-wise using offsets; Interface Analyzer surfaces struct params as composite inputs; Reports show field-level expected/actual diffs.

## Serialization / Persistence
Canonical JSON; `fields` embedded (they have no identity outside the struct). Interned as a `Type`.

## Validation rules
- Field offsets must be monotonic (structs) and consistent with `sizeBytes`/`alignBytes` as produced by the strategy.
- `packAlignment` present iff `isPacked`.
- `hasBitfields` ⇔ some field has `isBitfield=true`.
- Anonymous structs get a stable content-hash tag so their `id` is deterministic.
- **(v1.1)** Layout **must** originate from the profile-selected `ILayoutStrategy`. The Semantic Resolver may not compute offsets itself, and no core module may branch on compiler identity to adjust layout. (Enforced by the architecture test that forbids layout arithmetic outside a registered strategy.)
- **(v1.1)** A strategy must be **deterministic and total**: identical `(recordShape, abi, layoutRules)` ⇒ identical layout (required by D1). If a strategy cannot lay out a record, it raises a `Semantic` `Diagnostic` of severity `Error` rather than guessing.
