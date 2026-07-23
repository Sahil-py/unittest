---
name: project-roadmap-v1
description: Finalized CAN Do It V1.0 roadmap + architecture freeze (post-M9). M0-M9 frozen; M10+ extends.
metadata: 
  node_type: memory
  type: project
  originSessionId: 8da3a320-3c2e-46f7-b0ea-62b4512fac00
---

**Architecture FROZEN at M0-M9** (Core, Profile/CompilerProfile, Frontend, Semantic, Analysis, Generation, Harness Runtime, Strategy, TestGen, flat C ABI, compiler-independent design). Extend existing modules; add a new module ONLY for a genuinely new concern (persistence/oracle/coverage). No new architectural layers unless a critical defect. Full review: `native/docs/Architecture-Freeze-and-Roadmap.md` + `Architecture-Review-toward-V1.md`.

**Finalized V1.0 roadmap (dependency-ordered):**
- **M10** Test-Case Model & Persistence [new] — canonical source of truth; generated C/reports/exec-metadata/UI-state/exports are all RENDERINGS of a TestCase. Schema VERSIONED from day one + migration. Fields: CUT, inputs, globals, stub config, oracle, requirement links, coverage meta, execution history, result, version (define now, populate later).
- **M10b** `IExecutionBackend` interface [new, pulled forward from M17] — engine backend-independent; Host(MSVC) impl first. Prereq of M11/M13/M14 (they all execute).
- **M11** Oracle & Verification Engine — golden(record/replay)/user/spec oracle; verification; stub expectations; global-state verify; regression compare. **Regression oracle ≠ Correctness oracle** (state in product).
- **M12** Native TASKING Validation — PARALLEL de-risking gate, license-gated, NOT blocking M11; gates M13 (or M13 proceeds under documented ctc-safety constraint). NO license bypass.
- **M13** Source-level coverage instrumentation (stmt/branch/decision; MC/DC scoped by ASIL). Must survive ctc.
- **M14** Coverage-driven generation (scoped: coverage as stopping criterion + gap-closing; full symbolic ATG post-V1.0).
- **M15** ✅ DONE Test selection/minimization → `native/Selection/` ([[project-m15-selection]]). Verification-aware: score ranks (6 dims), invariants gate (coverage/req/oracle/regression/boundary preserved). Proven 11→8, coverage+reqs preserved. (Optimal ILP + RTS remain post-V1.0.)
- **M16** Certification & reporting (+ Requirements Import — external reqs). Oracle provenance in reports. **Pre-M16 data-model review DONE** (`native/docs/Architecture-Review-Before-M16.md`): schema is provably additive (missing fields default + unknown keys ignored + migrate() hook) → **Architecture confirmed frozen for M16–M18**, no breaking changes needed. M16's FIRST task = additive `requirements[]` registry {id,text,source,importance,asil,status,external_key} on TestProject + `TestCase.requirement_ids[]` (today requirement_links = free-text descriptions, no stable id). Also additive in M16: persist `coverage_plan` (id→{line,kind,text}) for self-describing evidence + fix latent coverage_blocks id-drift risk; `run_id`+`is_regression` on ExecutionRecord. Deferred additive: ExecutionRecord.metadata[] (M17 backend data), persisted verification_score (M15/M16), TestProject id/uuid (M18). No placeholders added now (schema additive; shapes designed at their milestone).
- **M17** ✅ DONE Execution platform → `native/Execution/` ([[project-m17-execution]]). Pluggable backends via BackendManager, capability-discovered; Host-MSVC(exec)+GCC(tricore build)+TASKING skeleton. Contract frozen. Proven same TestProject across backends, config-only switch. (native-ctc-run under M12; target/sim post-V1.0.)
- **M18** CanDoIt UI integration, preceded by a Public Engine API / ABI Facade (expose pipeline through flat C ABI). **M18A ✅ DONE** ([[project-m18a-ui-integration]]): ABI facade 1.1 (engine info/profiles/backends/project create-open) + WinForms Start Center gateway (Tools→Unit Test tile→EngineGatewayForm). Verified native+managed+app-compiles. Remaining M18 phases: wire Import/Analyze/Generate/Run/Coverage/Reports screens to the cdi_project handle.

Gaps I added to the plan: Execution-Backend interface early (Change 1), ABI facade pre-M18 (Change 3), Requirements Import (Change 4). Elevated input-modeling (structs/pointers) to tracked V1.0 extension. See [[project_m9_testgen]], [[feedback_tasking_first_priority]].
