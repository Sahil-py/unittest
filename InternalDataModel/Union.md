# Entity: Union (Type subtype)

> **Version:** 1.1
> **Modified because:** Accepted Finding **AR-17 — Compiler Layout Strategy**
> **Reason:** Union size/alignment (and any packing interaction) follow compiler-specific record-layout rules, for the same reasons as `Struct`. Layout is now computed by the profile-selected `ILayoutStrategy`, not by the Semantic Resolver.
> **Backward Compatibility:** **No field changed**; only the producer of the layout result changes. Profiles without `layoutRules` use `StandardCLayout` (v1.0-identical results). **MINOR** bump.
> **Migration Notes:** See [MigrationNotes.md](../MigrationNotes.md#ar-17--compiler-layout-strategy).

---

## Purpose
A record type whose fields overlap at offset 0; its size is the largest member (plus alignment padding). **Size and alignment are computed by the profile-selected `ILayoutStrategy`** (`CompilerProfile.layoutRules.unionAlignment` et al.), not by a hard-coded core routine. Common for SFR access patterns and type-punning. Generators must know the active member semantics is undefined, so tests typically set one member and read via another explicitly.

## Owner module
**Semantic Resolver** (owns the entity; **delegates layout computation to `ILayoutStrategy`** — see `CompilerProfile.md §LayoutRules`).

## Unique identifier
`id` = `"union:<scope>/<tag-or-anon-hash>"`. Example: `"union:inc/io.h/Ifx_CTRLA_U"`.

## Fields
> Inherits `Type` common fields, `typeKind = Union`. Adds:

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `tag` | string | Union tag (empty if anonymous) | Yes | No | null | `"Ifx_CTRLA_U"` |
| `members` | list<Field> | Overlapping members (all at offset 0) | No | Yes | `[]` | `[…]` |
| `isPacked` | bool | Packing applied (neutral fact) | No | Yes | `false` | `false` |
| `isComplete` | bool | Fully defined vs forward-declared | No | Yes | `true` | `true` |
| `largestMember` | string | Name of the size-determining member | Yes | No | null | `"U"` |
| `definitionSpan` | SourceSpan | Where defined | Yes | No | null | `{…}` |

Reuses the **Field** value object from `Struct.md`, but every member has `offsetBytes = 0`.

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| Field (member) | **One-to-Many** (composition) | Owns overlapping members. |
| Type (member types) | **Many-to-One** each | Members reference other types. |
| Variable/Parameter | **One-to-Many** | Union-typed data. |
| Typedef | **One-to-Many** | Often aliased. |

## Producers / Consumers
Semantic Resolver produces. Generators construct a union by writing one member; comparisons default to byte-wise unless a member is specified. Interface Analyzer notes overlap so test authoring avoids reading an uninitialized member.

## Serialization / Persistence
As `Struct`.

## Validation rules
- All members `offsetBytes = 0`.
- `sizeBytes` = size of `largestMember` rounded to `alignBytes`, **as computed by the profile-selected `ILayoutStrategy`**.
- Anonymous unions get a deterministic content-hash tag.
- **(v1.1)** Layout must originate from the strategy; the Semantic Resolver may not compute union size/alignment itself. Strategies are deterministic and total (D1).
