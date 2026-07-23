# Entity: Dependency

## Purpose
A single **need** of a unit under test: an external symbol, type, header, or intrinsic that must be satisfied (by inclusion or by a stub) for the UUT to build and run in isolation. Dependencies are the direct input to Stub Generation and the "what must I provide" list for a `TestEnvironment`.

## Owner module
**Interface Analyzer**.

## Lifecycle
`Discovered` (walking the UUT call-graph slice / references) → `Classified` (internal/stub/library/intrinsic/indirect) → `Satisfied` (by include or a `Stub`) → immutable per revision (re-derived when the UUT or code changes).

## Unique identifier
`id` = `"dep:<environment-id>/<symbol-or-header>"`. Example: `"dep:env:util/checksum/crc32"`.

## Fields
> Plus common envelope fields.

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `environment` | Ref<TestEnvironment> | Environment that has this need | No | Yes | — | `"env:util/checksum"` |
| `dependencyKind` | enum<Function, Variable, Type, Header, Intrinsic, IndirectCall, Library, Macro> | What is needed | No | Yes | — | `"Function"` |
| `targetSymbol` | Ref<Symbol> | The needed symbol (if symbol-based) | Yes | No | null | `"sym:lib/crc32"` |
| `targetType` | Ref<Type> | The needed type (if type-based) | Yes | No | null | null |
| `headerPath` | string | Header to include (if header-based) | Yes | No | null | null |
| `classification` | enum<Internal, MustStub, LibraryLink, IntrinsicEmulate, IndirectStub> | Resolution strategy | No | Yes | `MustStub` | `"MustStub"` |
| `satisfiedBy` | Ref<Stub> | Stub satisfying it (if stubbed) | Yes | No | null | `"stub:env:util/checksum/crc32"` |
| `reason` | string | Why it is a dependency | Yes | No | null | `"external undefined function called by UUT"` |
| `originCallSites` | list<Ref<CallSite>> | Where the need arises | Yes | No | `[]` | `["call:util.c#15:9"]` |

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| TestEnvironment | **Many-to-One** | Belongs to one environment. |
| Symbol/Type | **Many-to-One** | The needed thing. |
| Stub | **One-to-One** (when stubbed) | Satisfied by a generated stub. |
| CallSite | **Many-to-Many** | Arises from one or more call sites. |

## Producers / Consumers
Interface Analyzer produces & classifies (uses `CompilerProfile.intrinsics` to tag intrinsic deps). Stub Generator consumes `MustStub`/`IntrinsicEmulate`/`IndirectStub`; Build Orchestrator consumes `LibraryLink`; Reports show the dependency/stub inventory.

## Serialization / Persistence
Canonical JSON, Project Database, revision-scoped.

## Validation rules
- Exactly one of `targetSymbol`/`targetType`/`headerPath` set, consistent with `dependencyKind`.
- `classification=IntrinsicEmulate` requires the target to be a profile-recognized intrinsic.
- `satisfiedBy` set ⇔ classification implies a stub and generation succeeded.
