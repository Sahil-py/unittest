# Entity: Stub

## Purpose
A generated replacement for a dependency (external function, indirect callee, or emulated intrinsic) that lets the UUT build and run in isolation while being **controllable** (programmable returns/out-params) and **observable** (call recording). The `Stub` entity is the neutral *model* of the stub's control surface; the actual generated source is an artifact referenced by hash.

## Owner module
**Stub Generator** (renders via the profile's emit dialect; the entity itself is compiler-neutral).

## Lifecycle
`Planned` (from a `Dependency`) → `Generated` (source artifact produced) → `Bound` (test cases program it) → regenerated if the dependency signature changes.

## Unique identifier
`id` = `"stub:<environment-id>/<symbol>"`. Example: `"stub:env:util/checksum/crc32"`.

## Fields
> Plus common envelope fields.

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `environment` | Ref<TestEnvironment> | Owning environment | No | Yes | — | `"env:util/checksum"` |
| `dependency` | Ref<Dependency> | The need it satisfies | No | Yes | — | `"dep:env:util/checksum/crc32"` |
| `stubbedSymbol` | Ref<Symbol> | Symbol being replaced | Yes | No | null | `"sym:lib/crc32"` |
| `signature` | Ref<Type> | Function signature (or fn-ptr type) | No | Yes | — | `"type:fnptr(uint32;uint32,uint32)"` |
| `stubKind` | enum<FunctionStub, IntrinsicEmulation, IndirectCallback, VariableStub> | What is stubbed | No | Yes | — | `"FunctionStub"` |
| `controlSurface` | StubControlSurface | Programmable behavior (see below) | No | Yes | — | `{returnMode:"perCall"}` |
| `sourceArtifact` | ArtifactRef | Generated stub source (hash) | Yes | No | null | `"sha256:be31…"` |
| `emitDialectTag` | string | Neutral tag of the dialect used to render | No | Yes | — | `"profile:tasking/10.2r1/tc1.8"` |
| `isPartialMock` | bool | Optionally calls the real symbol | No | Yes | `false` | `false` |

`StubControlSurface` (value object, neutral): `{ returnMode: enum<fixed,sequence,perCall,callback>, outParams: list<{paramIndex:int, mode}>, recordCalls:bool, expectCallCount:int?, expectArgMatchers: list<Matcher> }`.

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| TestEnvironment | **Many-to-One** | Belongs to one environment. |
| Dependency | **One-to-One** | Satisfies exactly one dependency. |
| Symbol | **Many-to-One** | Replaces a symbol. |
| TestCase | **Many-to-Many** | Test cases program stub behavior per case. |
| Type / FunctionPointerType | **Many-to-One** | Signature. |

## Producers / Consumers
Stub Generator produces (source via `IEmitDialect`, sizes via ABI, intrinsic bodies via `CompilerProfile.intrinsics`). Driver binds stub control to test cases; Test Executor records stub calls; Reports show stub interactions.

## Serialization / Persistence
Neutral `Stub` model in the Project Database; generated source in the Artifact Store (`sourceArtifact`). Revision-scoped.

## Validation rules
- `stubKind=IntrinsicEmulation` requires the dependency to be a profile-recognized intrinsic with a `replacementStrategy`.
- `controlSurface.outParams` indices must be valid pointer/out parameters of `signature`.
- `sourceArtifact` present once `status ≥ Generated`.
- The `Stub` model contains **no compiler syntax**; syntax lives only in the generated artifact.
