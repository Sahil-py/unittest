# Entity: TestCase

## Purpose
A concrete, executable test: input values, stub programming, and expected outputs for a UUT. The heart of the test suite. A TestCase is deterministic **data** (a driver runs it); its author may be a human, an import, or accepted AI advice — but once created it is authoritative and AI-independent.

## Owner module
**Test authoring** flow (user/UI); AI-accepted cases are promoted here. Persisted by the Project Database.

## Lifecycle
`Draft` → `Ready` (all required inputs/expectations set) → `Executed` (produces `TestExecution`) → may be `Superseded` by edits (new revision). Never auto-modified by AI.

## Unique identifier
`id` = `"tc:<environment-id>/<seq>"`. Example: `"tc:env:util/checksum/001"`.

## Fields
> Plus common envelope fields.

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `environment` | Ref<TestEnvironment> | Owning environment | No | Yes | — | `"env:util/checksum"` |
| `name` | string | Human-readable case name | No | Yes | — | `"empty buffer returns 0"` |
| `inputs` | list<ValueBinding> | Input values (params + globals) | No | Yes | `[]` | `[{slot:"param:…#1",value:0}]` |
| `stubProgramming` | list<StubProgramming> | Per-stub return/out/expectation | Yes | No | `[]` | `[{stub:"…/crc32",returns:0}]` |
| `expectedOutputs` | list<ExpectedBinding> | Expected return/out-params/globals | No | Yes | `[]` | `[{slot:"return",value:0}]` |
| `compareRules` | list<CompareRule> | Tolerances/matchers per output | Yes | No | `[]` | `[{slot:"return",match:"exact"}]` |
| `author` | enum<User, Import, AIAccepted, BoundaryGen> | Provenance | No | Yes | `User` | `"AIAccepted"` |
| `aiProvenance` | Ref<AIContext> | If AI-suggested, the advice origin | Yes | No | null | `"aictx:env:util/checksum/17"` |
| `enabled` | bool | Included in runs | No | Yes | `true` | `true` |
| `tags` | list<string> | Grouping/filter tags | Yes | No | `[]` | `["boundary"]` |

`ValueBinding`/`ExpectedBinding` are neutral: `{ slot: Ref, value: JsonValue, encoding? }`. Struct/array values are neutral nested JSON matched to `Type` layout by the driver.

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| TestEnvironment | **Many-to-One** | Belongs to one environment. |
| Parameter/Variable (slots) | **Many-to-Many** | Binds interface slots to values. |
| Stub | **Many-to-Many** | Programs stub behavior. |
| TestExecution | **One-to-Many** | Executed across revisions/targets. |
| SkeletonTest | **One-to-One** (if promoted) | Origin scaffold. |
| AIContext | **Many-to-One** | Optional AI provenance. |

## Producers / Consumers
Authoring flow/UI produce; boundary generator may create deterministic cases; AI-accepted advice is promoted here (with `author=AIAccepted`, retaining provenance but marked authoritative once accepted). Driver executes it; Reports show per-case outcomes.

## Serialization / Persistence
Canonical JSON, Project Database, revision-scoped. Values are neutral JSON — no compiler or parser coupling.

## Validation rules
- Every environment `In`/`InOut` input has a binding (or a documented default); every expected output slot present.
- `author=AIAccepted` ⇒ `aiProvenance` set; the case is nonetheless `authoritative=true` (a human accepted it).
- Values must be type-compatible with their slot's `Type` (checked at bind time, not by executing AI).
- A `TestCase` never depends on an unaccepted `AdviceRecord`.
