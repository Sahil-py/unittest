# Entity: SkeletonTest

## Purpose
An **empty test scaffold** generated from an environment's interface: typed input slots, expected-output slots, stub-programming slots, and deterministic boundary hints — ready for a human or the AI Advisor to fill. It is the structured target that keeps AI a pure data-filler (AI reads a skeleton, proposes values; a human accepts them into a `TestCase`).

## Owner module
**Skeleton Generator**.

## Lifecycle
`Generated` (one per entry, plus boundary-derived variants) → `Filled` (becomes/produces a `TestCase`) → may be regenerated if the interface changes. A skeleton itself is never executed.

## Unique identifier
`id` = `"skel:<environment-id>/<n>"`. Example: `"skel:env:util/checksum/1"`.

## Fields
> Plus common envelope fields.

| Name | Type | Description | Nullable | Required | Default | Example |
|---|---|---|---|---|---|---|
| `environment` | Ref<TestEnvironment> | Owning environment | No | Yes | — | `"env:util/checksum"` |
| `entryPoint` | Ref<Function> | UUT entry this scaffolds | No | Yes | — | `"fn:util.c/checksum"` |
| `inputSlots` | list<InputSlot> | Typed, empty input placeholders | No | Yes | `[]` | `[{ref:"param:…#0",type:"…"}]` |
| `expectedSlots` | list<ExpectedSlot> | Typed, empty expected-output placeholders | No | Yes | `[]` | `[{ref:"return",type:"uint32"}]` |
| `stubSlots` | list<StubSlot> | Empty stub-return placeholders | Yes | No | `[]` | `[{stub:"stub:…/crc32"}]` |
| `boundaryHints` | list<BoundaryHint> | Deterministic hints (min/max/zero/null) from types | Yes | No | `[]` | `[{slot:"…#0",hint:"INT_MIN"}]` |
| `suggestedPartitions` | list<Partition> | Equivalence classes derived from types/enums | Yes | No | `[]` | `[{slot:"…",values:[…]}]` |
| `filledInto` | Ref<TestCase> | The test case created from it (if filled) | Yes | No | null | `"tc:env:util/checksum/001"` |

All slot/hint objects are neutral value objects; hints come from `Type`/ABI (never AI).

## Relationships
| Related entity | Cardinality | Notes |
|---|---|---|
| TestEnvironment | **Many-to-One** | Belongs to one environment. |
| Function (entry) | **Many-to-One** | Scaffolds one entry. |
| TestCase | **One-to-One** (when filled) | Produces a concrete test case. |
| AIContext | **One-to-Many** | AI reads skeletons to propose values. |

## Producers / Consumers
Skeleton Generator produces (boundary hints from `Type`/`Abi`). Consumed by the UI (manual fill), the AI Advisor (suggest fills → advice), and the test authoring flow that promotes a filled skeleton to a `TestCase`.

## Serialization / Persistence
Canonical JSON; optional scaffold artifact (e.g. a JSON/template file) in the Artifact Store. Project Database, revision-scoped.

## Validation rules
- Every non-`In` interface element yields an `expectedSlot`; every `In`/`InOut` yields an `inputSlot`.
- Boundary hints/partitions are deterministic (derived from types); they carry `authoritative=true` because they are not AI-derived.
- `filledInto` set ⇔ a `TestCase` was created from this skeleton.
