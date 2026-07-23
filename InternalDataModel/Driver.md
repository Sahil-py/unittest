# Entity: Driver

## Purpose
The generated **test harness** for an environment: it arranges inputs, invokes the UUT, captures outputs, programs stubs, hooks the coverage runtime, and emits results via the neutral result protocol. The `Driver` entity is the neutral *model* of the harness; the generated source is an artifact referenced by hash. It is data-parameterized so new test vectors do **not** require regeneration.

## Owner module
**Driver Generator** (renders via the profile's emit dialect + ABI; entity is compiler-neutral).

## Lifecycle
`Planned` → `Generated` (source artifact) → `Built` (part of the test executable) → regenerated only when the interface/stub set changes (not when test data changes).

## Unique identifier
`id` = `"driver:<environment-id>"`. Example: `"driver:env:util/checksum"`.

## Fields
> Plus common envelope fields.

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `environment` | Ref<TestEnvironment> | Owning environment | No | Yes | — | `"env:util/checksum"` |
| `entryPoints` | list<Ref<Function>> | UUT functions invoked | No | Yes | — | `["fn:util.c/checksum"]` |
| `inputBindingPlan` | list<InputBinding> | How inputs are set per case | No | Yes | `[]` | `[…]` |
| `outputCapturePlan` | list<OutputCapture> | How outputs are observed | No | Yes | `[]` | `[…]` |
| `stubBindings` | list<Ref<Stub>> | Stubs the driver programs | Yes | No | `[]` | `["stub:env:util/checksum/crc32"]` |
| `callConventionPlan` | JsonValue | Neutral marshaling plan (on-target ABI) | Yes | No | null | `{ "abi":"default" }` |
| `resultProtocol` | enum<Stdout, MemorySection, Socket, DebuggerProbe> | How results are emitted | No | Yes | `Stdout` | `"Stdout"` |
| `coverageHooks` | bool | Coverage runtime hooks embedded | No | Yes | `false` | `true` |
| `sourceArtifact` | ArtifactRef | Generated driver source (hash) | Yes | No | null | `"sha256:cd47…"` |
| `emitDialectTag` | string | Neutral tag of the dialect used | No | Yes | — | `"profile:tasking/10.2r1/tc1.8"` |

`InputBinding`/`OutputCapture` are neutral value objects mapping a `Parameter`/`Variable` ref to a data slot and a compare rule (scalar, struct member-wise, array, float tolerance).

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| TestEnvironment | **One-to-One** | One driver per environment. |
| Function (entry) | **One-to-Many** | Invokes UUT entries. |
| Stub | **One-to-Many** | Programs stubs. |
| TestCase | **One-to-Many** | Runs many cases through data tables. |

## Producers / Consumers
Driver Generator produces (marshaling from `CompilerProfile.abi`, spelling from `IEmitDialect`). Build Orchestrator compiles it; Test Executor runs it and reads the result protocol; Coverage relies on its hooks.

## Serialization / Persistence
Neutral `Driver` model in the Project Database; generated source in the Artifact Store. Revision-scoped.

## Validation rules
- `inputBindingPlan`/`outputCapturePlan` must cover all environment `inputs`/`outputs`.
- `callConventionPlan` required when `TestEnvironment.buildConfig.targetKind ≠ Host`.
- Data tables (test vectors) are **not** embedded here — they come from `TestCase`s at run time (so new data needs no regeneration).
