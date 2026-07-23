# Entity: TestEnvironment

## Purpose
The container that binds everything needed to test a Unit Under Test (UUT): the entry function(s), the computed interface (inputs/outputs), the dependency/stub set, the generated driver, and the test cases. It is the top-level "test unit" a user works with (the analogue of a VectorCAST environment) and the aggregate that ties `Architecture`'s `UnitUnderTest + InterfaceModel` together.

## Owner module
**Interface Analyzer** (creates + computes the interface); Generators populate stubs/driver; users/AI populate test cases.

## Lifecycle
`Created` (UUT selected) → `Analyzed` (interface + dependencies) → `Generated` (stubs + driver + skeletons) → `Populated` (test cases) → `Built` → `Executed` → revisioned. Re-analyzed when the UUT's code changes.

## Unique identifier
`id` = `"env:<uut-scope>/<uut-name>"`. Example: `"env:util/checksum"`.

## Fields
> Plus common envelope fields.

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `project` | Ref<Project> | Owning project | No | Yes | — | `"proj:ivi_headunit"` |
| `unitUnderTest` | list<Ref<Function>> | Entry function(s) under test | No | Yes | — | `["fn:util.c/checksum"]` |
| `buildConfig` | Ref<BuildConfiguration> | Config used to build this environment | No | Yes | — | `"bcfg:ivi/default"` |
| `inputs` | list<Ref<Parameter>|Ref<Variable>> | Interface inputs (params + read globals) | No | Yes | `[]` | `["param:fn:util.c/checksum#0"]` |
| `outputs` | list<Ref<Parameter>|Ref<Variable>> | Interface outputs (return, out-params, written globals) | No | Yes | `[]` | `["var:util.c/g_counter"]` |
| `dependencies` | list<Ref<Dependency>> | External needs | No | Yes | `[]` | `["dep:env:util/checksum/crc32"]` |
| `stubs` | list<Ref<Stub>> | Generated stubs | Yes | No | `[]` | `["stub:env:util/checksum/crc32"]` |
| `driver` | Ref<Driver> | Generated harness | Yes | No | null | `"driver:env:util/checksum"` |
| `skeletons` | list<Ref<SkeletonTest>> | Empty scaffolds | Yes | No | `[]` | `["skel:env:util/checksum/1"]` |
| `testCases` | list<Ref<TestCase>> | Concrete tests | Yes | No | `[]` | `["tc:env:util/checksum/001"]` |
| `isolationPolicy` | enum<StrictUnit, Integration> | Stub-everything vs include-internal-callees | No | Yes | `StrictUnit` | `"StrictUnit"` |
| `status` | enum<Created, Analyzed, Generated, Populated, Built, Executed, Stale> | Lifecycle state | No | Yes | `Created` | `"Executed"` |

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| Project | **Many-to-One** | Belongs to one project. |
| Function (UUT) | **One-to-Many** | One or more entry functions. |
| Dependency | **One-to-Many** | Owns its dependencies. |
| Stub | **One-to-Many** | Owns generated stubs. |
| Driver | **One-to-One** | One driver per environment. |
| SkeletonTest / TestCase | **One-to-Many** | Owns scaffolds & tests. |
| BuildConfiguration | **Many-to-One** | Built under one config. |

## Producers / Consumers
Interface Analyzer creates & computes; Generators fill stubs/driver/skeletons; Build Orchestrator builds it; Test Executor runs it; Report Engine reports per environment; AI reads it (snapshot) to suggest test cases.

## Serialization / Persistence
Canonical JSON with `Ref<>` children. Generated source lives in the Artifact Store; the environment holds refs. Project Database, revision-scoped.

## Validation rules
- Every `Dependency` classified `MustStub`/`IntrinsicEmulate`/`IndirectStub` must have a `Stub` before `status ≥ Built`.
- `inputs`/`outputs` must be consistent with the UUT `Parameter.direction` and global read/write `Reference`s.
- `isolationPolicy` determines which callees are stubbed vs included; changing it re-derives dependencies.
