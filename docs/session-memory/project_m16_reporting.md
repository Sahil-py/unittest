---
name: project-m16-reporting
description: "M16 Requirements Import, Traceability & Certification Reporting in candoit/native/Reporting + additive TestModel schema v2. Reports are pure consumers of persisted data."
metadata: 
  node_type: memory
  type: project
  originSessionId: 8da3a320-3c2e-46f7-b0ea-62b4512fac00
---

**M16 = Requirements Import + Evidence Mgmt + Traceability + Certification Reporting.** New module `candoit/native/Reporting/` (consumer of TestModel; +Coverage only for plan capture; no redesign). Reports produced SOLELY from persisted data + deterministic derivations — Reporting cannot execute tests by construction. Frozen-arch V1.0 line ([[project_roadmap_v1]]).

**Additive TestModel schema v1→v2 (kCurrentSchemaVersion=2):** all fields default on read → v1 docs load unchanged (proven). New: `TestProject.requirements[]` (RequirementSpec{id,text,source,importance,asil,status,external_key}); `TestProject.coverage_plan` (CoveragePlanData{points[],decisions[],conditions[]} — plain data, engine-free, self-describing coverage evidence); `TestCase.requirement_ids[]` (stable ids into registry, alongside free-text requirement_links); `ExecutionRecord.run_id`+`is_regression`+`metadata[]`(key/val). serialization.cpp extended additively; migrate() v1→v2 = documented no-op. oracle_engine.verify() now sets rec.run_id + rec.is_regression (minimal additive populate, not redesign).

Reporting API (reporting/reporting.h): `RequirementsBuilder::derive_from_cases` (1 req per distinct link text, stable ids REQ-0001…, source strategy, links requirement_ids, idempotent) + `import_delimited` (ext "external_key|text|importance|asil"; merges by text→source strategy+import, else new source import). `capture_coverage_plan(coverage::CoveragePlan→project)`. Derived: `rollup_coverage(plan,fired_ids)` (stmt=statement+case pts; decision=both outcomes fired; branch=2/decision+cases; condition=both fired), `project_fired_ids`/`requirement_fired_ids`, `tests_for_requirement` (by ids, fallback link text), `requirement_status` (verified/failed/not-run/no-tests, derived not persisted). Reports (Markdown): `traceability_matrix`, `certification_report` (identity+summary+coverage rollup+oracle provenance[class+kind, golden=regression note]+per-req evidence+honest caveats[backend, golden≠correctness, MC/DC future]).

**PROVEN: 3045 tests pass both configs /W4 /WX. v1 doc loads w/ defaults; all new fields round-trip; derive idempotent; import merge+new; rollup deterministic; MARQUEE: full pipeline→serialize→RELOAD→report from persisted only = 9 tests/4 reqs/7 cov points, derived stmt/branch/decision 100%.** Docs: `native/docs/M16-CertificationReporting.md` + `native/docs/DataDictionary.md` (every persisted field: version-introduced/purpose/future-consumers). Pre-M16 review: `native/docs/Architecture-Review-Before-M16.md` (frozen M16-M18).

Next per roadmap: M17 additional execution backends (metadata[] field ready). Deferred additive: persisted verification_score (M15), TestProject id/uuid (M18). M12 native TASKING license-gated (no bypass).
