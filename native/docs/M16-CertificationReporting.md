# M16 Requirements Import, Evidence Management, Traceability & Certification Reporting

M16 adds **Requirements as first-class entities**, persists the **coverage plan** and **execution
run/regression/backend metadata** identified in the pre-M16 architecture review, and introduces a
**Reporting** module that generates certification artifacts. Reporting is a **pure consumer** of the
canonical TestModel: every report is produced **solely from persisted data plus deterministic derived
calculations** — it never re-runs the engine and never mutates test semantics.

Modules touched (all additive; nothing redesigned):
- `TestModel` — additive schema **v1 → v2** (registry, ids, coverage plan, execution metadata).
- `TestModel/oracle_engine` — populates the new `run_id` / `is_regression` on records it already wrote.
- `Reporting/` (**new**) — requirements management + derived coverage + report generation.

## Additive model extensions (schema v2)
Implemented exactly as the review specified; each field defaults on read, so **every existing v1
project still loads** (proven by test).

| Extension | Location | Purpose |
|---|---|---|
| `requirements[]` (`RequirementSpec{id,text,source,importance,asil,status,external_key}`) | TestProject | First-class requirements registry with stable ids. |
| `requirement_ids[]` | TestCase | Stable-id links into the registry (alongside the human `requirement_links`). |
| `coverage_plan` (`points[] / decisions[] / conditions[]`) | TestProject | Self-describing coverage evidence — the meaning of the persisted fired ids, no re-instrumentation needed. |
| `run_id`, `is_regression`, `metadata[]` | ExecutionRecord | Group records into runs; store regression history; backend-specific data (M17). |

Backward compatibility is a property of the serializer: missing fields default, unknown fields are
ignored, and `migrate()` documents the v1→v2 step as an intentional no-op (defaults suffice).

## Reporting module (consumer only)
`RequirementsBuilder`
- `derive_from_cases(project)` — registers one requirement per distinct `requirement_link` text
  (stable ids `REQ-0001…`, source `strategy`), links each case's `requirement_ids`. Idempotent.
- `import_delimited(project, text)` — imports external requirements
  (`external_key | text | importance | asil`); merges onto an existing requirement when the text
  matches (source becomes `strategy+import`), else registers a new one (`import`).

`capture_coverage_plan(plan, project)` — copies an in-memory M13 `CoveragePlan` into the persisted,
engine-free `CoveragePlanData`.

Deterministic derivations (no engine re-run): `rollup_coverage(plan, fired_ids)` →
statement/decision/branch/condition; `project_fired_ids` / `requirement_fired_ids`;
`tests_for_requirement`; `requirement_status` (`verified` / `failed` / `not-run` / `no-tests`).

Reports (Markdown): `traceability_matrix(project)` and `certification_report(project)`.

## The seven M16 outputs — all producible from persisted data
| Output | How it is derived |
|---|---|
| Requirement Traceability Matrix | `requirements[]` × `tests_for_requirement` × derived coverage/oracle/status |
| Test ↔ Requirement | `TestCase.requirement_ids` → `requirements[]` |
| Requirement ↔ Coverage | union of the requirement's tests' `coverage.covered_blocks` rolled up against `coverage_plan` |
| Requirement ↔ Oracle | the requirement's tests' `OracleSpec` (classification + kind) |
| Requirement ↔ Execution History | the requirement's tests' `history[]` (per `run_id`) |
| Requirement ↔ Regression History | `history[]` records where `is_regression == true` |
| Certification evidence | project summary + coverage roll-up + oracle provenance + per-requirement evidence + honest caveats |

## Validation (host backend where needed; pure-model tests always run)
| Test | Result |
|---|---|
| v1 document loads with defaulted new fields | pass (backward compatible) |
| every new field round-trips serialize→deserialize | pass |
| `derive_from_cases` assigns stable ids, links tests, idempotent | pass |
| `import_delimited` merges by text + registers new | pass |
| `rollup_coverage` derives stmt/decision/branch deterministically | pass |
| **full pipeline → serialize → RELOAD → report from persisted data only** | pass — matrix + certification report contain REQ ids, coverage %, oracle provenance, run id, backend |

Both configs `/W4 /WX` clean.

## Honest scope
- Requirement `status` is **derived at report time** (not persisted) from last results, so it never
  goes stale.
- The certification report states its own caveats: which backend(s) actually ran (native TASKING
  ctc remains the license-gated M12 milestone), that golden oracles are **regression** oracles not
  correctness oracles, and that coverage is source-level (MC/DC independence is a future increment).
- Reporting depends only on `TestModel` (+ `Coverage` for the one plan-capture helper). It cannot and
  does not execute tests — that keeps "reports come only from persisted evidence" true by construction.
