# CanDoIt Persisted Data Dictionary

The canonical `TestProject` (module `TestModel`) is the single source of truth. Generated C,
reports, execution metadata, and UI state are **renderings** of it. This dictionary documents every
**persisted** field — i.e. everything `TestModel/src/serialization.cpp` writes and reads. Transient
run outputs (`VerificationReport`, `SelectionResult`, in-memory `CoveragePlan`/`CoverageSummary`) are
**not** persisted and are excluded.

**Schema version:** current = **2**.
- **v1** (M10): baseline — cases, cuts, stub_sigs, extern_globals, coverage_enabled.
- **v2** (M16): additive — requirements registry, `requirement_ids`, persisted coverage plan,
  execution `run_id`/`is_regression`/`metadata`.
- **M17** (execution platform): introduced **no persisted fields**. `ExecutionResult` is a transient
  run output (not persisted); backend identity/data is recorded above the seam via the existing
  `ExecutionRecord.backend` + `ExecutionRecord.metadata` (v2). Schema stays at v2.

**Compatibility rule (enforced by the serializer):** additions are new keys with defaults; missing
keys default on read; unknown keys are ignored; `migrate()` handles any non-additive step. A v1
document therefore loads unchanged and is stamped forward to v2. **No field is ever removed,
renamed, or retyped.**

---

## TestProject — the persisted document
| Field | Type | Introduced | Purpose | Future consumers |
|---|---|---|---|---|
| `schema_version` | int | v1 (M10) | Persisted-shape version; drives migration. | All loaders; M18 UI compat. |
| `name` | string | v1 (M10) | Human project name. | M16 reports; M18 UI. |
| `profile_id` | string | v1 (M10) | Compiler profile the CUTs belong to. | M16 reports; M17 backend selection. |
| `source_unit` | string | v1 (M10) | The `.c` translation unit. | M16 reports; M18 UI. |
| `cuts[]` | CutInfo | v1 (M10) | CUT signatures + embedded source (render context). | Renderer; M16; M18. |
| `stub_sigs[]` | StubSig | v1 (M10) | External signatures for stub rendering. | Renderer; M17. |
| `extern_globals[]` | ParamSig | v1 (M10) | External globals needing storage so harness links. | Renderer. |
| `coverage_enabled` | bool | v1 (M13) | CUT source is instrumented; emit per-test coverage. | Renderer; M16 coverage rollup. |
| `requirements[]` | RequirementSpec | **v2 (M16)** | First-class requirements registry (stable ids). | M16 traceability/cert; M18 UI. |
| `coverage_plan` | CoveragePlanData | **v2 (M16)** | Meaning of persisted coverage ids (self-describing evidence). | M16 coverage rollup; M18 coverage view. |
| `cases[]` | TestCase | v1 (M10) | The test cases. | Everything downstream. |

## TestCase — the canonical test
| Field | Type | Introduced | Purpose | Future consumers |
|---|---|---|---|---|
| `id` | int | v1 (M10) | Stable per-project id. | M18 UI key; all reports. |
| `name` | string | v1 (M10) | Unique test name (also the coverage/run label). | Renderer; oracle; coverage; M16. |
| `cut` | string | v1 (M10) | Function-under-test name. | Renderer; M16 grouping. |
| `category` | string | v1 (M8) | Strategy category (boundary, switch, nominal…). | M15 protection rules; M16; M18 filter. |
| `inputs[]` | InputValue | v1 (M10) | Parameter/global assignments. | Renderer; M15 dedup; M18 edit. |
| `stubs[]` | StubConfig | v1 (M10) | Stub configuration + expectations. | Renderer; oracle; M16. |
| `oracle` | OracleSpec | v1 (M10) | How the expected result is obtained + values. | Oracle; M16 provenance. |
| `requirement_links[]` | string[] | v1 (M10) | Human requirement labels (descriptions). | M16 (fallback link); registry derivation. |
| `requirement_ids[]` | string[] | **v2 (M16)** | Stable-id links into `requirements[]`. | M16 traceability; M18 UI. |
| `justification` | string | v1 (M14) | Why this test exists / gap it closes. | M16 evidence; M18 detail. |
| `coverage.covered_blocks[]` | uint32[] | v1 (M13) | Coverage point ids this test fired. | M15 selection; M16 rollup. |
| `last_result` | enum | v1 (M11) | Latest execution verdict. | M16 status; M18 badges. |
| `history[]` | ExecutionRecord | v1 (M11) | Append-only execution log. | M16 exec/regression history; M18. |

_Note: `CoverageMeta` persists only `covered_blocks` today; its `covered_branches` member is defined
but not yet serialized (reserved)._

## InputValue
| Field | Type | Introduced | Purpose | Future consumers |
|---|---|---|---|---|
| `kind` | enum {Parameter, Global} | v1 (M10) | Whether the target is a parameter or a global. | Renderer; M18. |
| `target` | string | v1 (M10) | Parameter/global name. | Renderer; M15 dedup. |
| `type` | string | v1 (M10) | C type of the target (for the local/cast). | Renderer. |
| `value` | string | v1 (M10) | C value token (e.g. `99`, `NULL`, `RED`). | Renderer; M15/M16. |

## StubConfig
| Field | Type | Introduced | Purpose | Future consumers |
|---|---|---|---|---|
| `name` | string | v1 (M10) | External function being stubbed. | Renderer. |
| `configure_return` | bool | v1 (M10) | Whether the stub returns a configured value. | Renderer. |
| `return_value` | int (long long) | v1 (M10) | The configured return. | Renderer. |
| `expect_called` | bool | v1 (M11) | Expect the stub to be called. | Oracle; M16. |
| `expected_call_count` | int (long long) | v1 (M11) | Expected number of calls. | Oracle; M16. |

## OracleSpec
| Field | Type | Introduced | Purpose | Future consumers |
|---|---|---|---|---|
| `classification` | enum {Automatic, StubDriven, UserRequired, Unknown} | v1 (M8/M10) | How the expected result is obtained. | M16 provenance; M18 badges. |
| `kind` | enum {None, Golden, User, Specification} | v1 (M11) | What baseline backs it (Golden = regression; User/Spec = correctness). | M15 oracle diversity; M16. |
| `reason` | string | v1 (M8) | Why this classification. | M16 evidence. |
| `has_expected_return` | bool | v1 (M11) | Whether a scalar expected return exists. | Renderer; M15 baseline; M16. |
| `expected_return` | int (long long) | v1 (M11) | The expected scalar/pointer return. | Renderer; oracle. |
| `expected_globals[]` | (name, int) | v1 (M11) | Expected global post-state. | Renderer; oracle. |
| `user_expression` | string | v1 (M11) | User-authored assertion (UserRequired). | Renderer; M16. |

## ExecutionRecord — one run of one test (append-only)
| Field | Type | Introduced | Purpose | Future consumers |
|---|---|---|---|---|
| `backend` | string | v1 (M11) | Backend that ran it (host-msvc, tricore-gcc, tasking-ctc, target…). | M16 caveats; M17. |
| `timestamp` | string | v1 (M11) | Deterministic run label. | M16; M18 timeline. |
| `result` | enum {Unknown, Pass, Fail, Error, Crash} | v1 (M11) | Verdict. | M16 status; M18. |
| `has_actual_return` | bool | v1 (M11) | Whether an actual return was captured. | Oracle; M16. |
| `actual_return` | int (long long) | v1 (M11) | Captured actual return. | M16 evidence. |
| `detail` | string | v1 (M11) | Free-text detail. | M16; M18 detail. |
| `run_id` | string | **v2 (M16)** | Groups records across tests into one verification run. | M16 exec/regression history; M18 grouping. |
| `is_regression` | bool | **v2 (M16)** | A fail that HAD a golden/user baseline. | M16 regression history; M18. |
| `metadata[]` | (key, value)[] | **v2 (M16)** | Backend-specific data (timing, cycles, memory, toolchain…). | M17 target/sim backends; M16/M18. |

## RequirementSpec — a registered requirement (registry entry)
| Field | Type | Introduced | Purpose | Future consumers |
|---|---|---|---|---|
| `id` | string | **v2 (M16)** | Stable key (`REQ-0001`) referenced by `requirement_ids`. | M16 traceability; M18 UI. |
| `text` | string | **v2 (M16)** | Requirement statement/description. | M16 reports; M18. |
| `source` | string | **v2 (M16)** | `strategy` / `import` / `strategy+import`. | M16 provenance. |
| `importance` | string | **v2 (M16)** | Free importance label (high/medium/low). | M16 prioritization; M18 sort. |
| `asil` | string | **v2 (M16)** | ASIL class (A–D / QM / ""). | M16 certification; M18. |
| `status` | string | **v2 (M16)** | Reserved (status is derived at report time; usually left empty). | M16/M18 (optional cache). |
| `external_key` | string | **v2 (M16)** | Originating id in the external tool (ReqIF/DOORS/CSV). | M16 round-trip to external tools. |

## CoveragePlanData — persisted meaning of coverage ids
| Field | Type | Introduced | Purpose | Future consumers |
|---|---|---|---|---|
| `points[]` | CoveragePointDef | **v2 (M16)** | Each probe: `id`, `kind`, `line`, `text`. | M16 rollup; M18 coverage view. |
| `decisions[]` | CoverageDecisionDef | **v2 (M16)** | Decision pairings: `true_id`, `false_id`, `line`, `condition`. | M16 decision/branch rollup; M14 (in-memory). |
| `conditions[]` | CoverageConditionDef | **v2 (M16)** | Condition pairings: `true_id`, `false_id`, `line`. | M16 condition rollup; future MC/DC. |

### CoveragePointDef
`id` (uint32) · `kind` (string: statement / decision-true / decision-false / condition-true /
condition-false / case) · `line` (uint32) · `text` (string). Introduced v2 (M16).

## CutInfo / StubSig / ParamSig — render context (persisted, not test semantics)
| Model.Field | Type | Introduced | Purpose |
|---|---|---|---|
| CutInfo.`name` / `return_type` / `returns_void` / `returns_scalar` | string/string/bool/bool | v1 (M10) | CUT signature for rendering + return capture. |
| CutInfo.`params[]` / `output_globals[]` | ParamSig[] | v1 (M10) | Parameters; scalar globals the CUT writes (oracle capture). |
| CutInfo.`source` | string | v1 (M10) | Embedded (possibly instrumented) CUT source for self-contained render. |
| StubSig.`name` / `return_type` / `returns_void` / `returns_scalar` / `params[]` | — | v1 (M10) | External signature for stub rendering. |
| ParamSig.`name` / `type` | string/string | v1 (M10) | A named typed slot. |

---

## Reserved / not-yet-persisted (documented so future additions stay additive)
| Item | Status | Planned milestone |
|---|---|---|
| `CoverageMeta.covered_branches` | defined, not serialized | when branch-id evidence is needed |
| Verification Score + selection decision (M15) | transient (`SelectionResult`) | persist in a later M15-report / M16 increment |
| `ExecutionRecord.metadata` population | field persisted; populated minimally today | M17 (target/sim timing/memory) |
| `TestProject` id/uuid | not present | M18 (multi-project UI), additive |

Every reserved item is an **additive** future change (new key + default); none forces a migration.
