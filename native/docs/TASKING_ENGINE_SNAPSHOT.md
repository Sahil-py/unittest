# TASKING_ENGINE_SNAPSHOT.md

**Canonical state of TASKING development at the point focus shifts to GCC/FreeRTOS (M20).**

Written as an engineering handoff. Assume no conversation history. Assume the reader is a senior
engineer who has never seen this code.

Date of snapshot: **2026-07-15**
Engine version: **v0.1.0 (debug)** · Public ABI: **1.9** · Native suite: **3143 passed / 0 failed**

## How to read this document

Every substantive claim is tagged. Do not treat these as interchangeable.

| Tag | Meaning |
|---|---|
| **[FACT]** | Directly observable in the code or a file on disk right now. |
| **[MEASURED]** | Produced by running something. The number is real but was true at a point in time. |
| **[HYPOTHESIS]** | Believed, with a stated reason, but NOT verified. May be wrong. |
| **[OPINION]** | Engineering judgement. Reasonable people may disagree. |

If you are about to act on a **[HYPOTHESIS]**, verify it first. This document contains several
examples of confident hypotheses that turned out to be wrong (see §9).

---

# SECTION 1 — Executive Summary

## Maturity

**[OPINION]** The engine is a **working analysis-and-generation pipeline** validated end-to-end on
a real production ECU corpus, but it is **not yet a product**. Specifically:

- Everything from **parse → analyse → plan → generate test model → render C harness** works on real
  code and is covered by 3143 passing tests.
- **Execution of a generated harness against real ECU code has never succeeded.** It has only
  succeeded on small/synthetic CUTs. This is the single largest gap.
- The **UI shows real engine data** but is not wired to execution, coverage, or reporting.

## Implemented

**[FACT]** M0 Core, M1 CompilerProfile, M3 Layout, M4 Frontend, M5 Semantic, M6 Program Analysis,
M7 Harness Generation, M8 Strategy, M9 TestGen, M10 TestModel, M11 Oracle, M13 Coverage,
M14 Expansion, M15 Selection, M16 Reporting, M17 Execution Platform, M18A UI integration.

## Verified

**[MEASURED]** — see §6 for the precise boundary of each claim.

- Native suite: **3143 passed, 0 failed**, exit 0, ~13 minutes wall clock.
- `StandardCLayout` verified **empirically against `tricore-elf-gcc` DWARF** (not just asserted).
- Generated harness **builds** with `tricore-elf-gcc` (for the small-CUT case).
- Host execution of generated tests works via **MSVC `cl.exe`** (small-CUT case).

## Partially implemented

- **M12 Compiler Validation** — TASKING `ctc.exe` backend exists as a skeleton. It is
  **licence-gated and UNAVAILABLE**. It returns structured errors. **It never fakes success.**
- **M13 Coverage** — implemented and unit-proven, but **not surfaced in the UI** and not run over
  the real corpus.
- **M16 Reporting** — implemented, consumes a reloaded project, but not wired to the UI.

## Known blockers

1. **[FACT]** A harness generated from a real ECU translation unit **does not compile**. Root cause
   is ECU/toolchain headers, not our generated code (see §4.6). Fix = the frozen **Compat**
   architecture (§3.4), which is designed but **not implemented**.
2. **[FACT]** **M4 records only a single token span per declaration.** There is no declaration
   extent. Therefore the source viewer cannot show a function body, and the renderer cannot slice
   declarations. M4 is frozen; this is a deliberate, disclosed limitation.

## Deferred

- Compat module + CUT-purity guard (designed, frozen, unimplemented).
- Execution/Run wiring to UI; coverage surfacing; reports in UI; project persistence in UI.
- M4.1 Source Span Metadata.
- Model gaps: call-count operators, must-not-be-called tri-state, stub argument expectations,
  non-integer stub returns.

## Confidence level

**[OPINION]** High confidence in **M1–M10** on the TASKING/TriCore corpus. Low confidence in
**anything downstream of "the harness compiles"** for real ECU code, because that has never
happened. Treat all execution/coverage claims as proven only for synthetic CUTs.

---

# SECTION 2 — Module Status

Status vocabulary: `Not Started` · `In Progress` · `Implemented` · `Validated` (implemented + proven
against the real corpus) · `Production Ready` (Validated + surfaced to user + no known blockers).

### M1 — CompilerProfile · **Validated**
- **Purpose.** Describe a target compiler: constructs, syntax, dialect metadata, and **target
  semantics needed for analysis** (scalar sizes/alignment, layout strategy, predefined macros).
- **Current implementation.** **[FACT]** Two profiles exist: `standard-c` and `tasking/tc1.8`.
  `resolve_abi(BuildCapabilities)` derives an ABI per options (ADR-015) rather than hardcoding one.
  Every ABI fact carries a `Confidence` (ADR-013). **[FACT]** M1 now also generates the target's
  standard headers — see §4.2 and `Profile/src/standard_headers.cpp`.
- **Remaining work.** No GCC profile exists (M20 will likely need one — **[HYPOTHESIS]**).
  `wchar_t` width is not modelled. TASKING scalar facts remain `Documented`, not `Verified`,
  because promoting them requires a licensed `ctc`.
- **Known risks.** **[OPINION]** The profile is the correct home for target truth, and most
  "engine bugs" so far have actually been profile gaps. Expect this to continue.

### M2 — Project Import · **Implemented**
- **Purpose.** Discover sources and include dirs for a project.
- **Current implementation.** **[FACT]** Include dirs are scanned from a root; EngineCli inserts the
  root plus discovered dirs (~170 for SAS_ECU).
- **Remaining work.** No compile_commands.json / build-system ingestion. Include dirs are guessed by
  directory scan, not derived from the real build.
- **Known risks.** **[HYPOTHESIS]** Scanning produces *too many* include dirs, which can mask a
  genuinely missing path and change include resolution order vs the real build.

### M3 — Layout / Source Manager · **Validated**
- **Purpose.** Compute struct/union/bit-field layout exactly as the target compiler would.
- **Current implementation.** **[FACT]** `StandardCLayout` + `TriCoreRecordLayout`.
  `GccDwarfBackend` compiles a probe with `tricore-elf-gcc`, dumps DWARF, and **derives the
  compiler's ABI empirically**, then asserts our algorithm reproduces it byte-for-byte.
- **[FACT] Key discovery already captured in `M3-ImplementationReport.md`:** `tricore-elf-gcc` is
  **not** a natural-alignment compiler — it follows the TriCore EABI (`double` aligns to **4**).
  This is why the test derives the ABI empirically instead of assuming.
- **Remaining work.** TASKING-native layout facts cannot be promoted from `Documented` to
  `Verified` without licensed `ctc`. `tricore-elf-gcc` **cannot** promote them (wrong ABI).
- **Known risks.** Low.

### M4 — Frontend (Lexer / Preprocessor / Parser) · **Validated · FROZEN**
- **Purpose.** Lex, preprocess, parse C into an AST.
- **Current implementation.** **[MEASURED]** 100% TU coverage of the SAS_ECU corpus (154 TUs).
- **Remaining work.** **[FACT] THE known limitation: only a single token span is recorded per
  declaration.** There is no `[start,end]` extent and no reliable line for a declaration.
- **Known risks.** **[FACT]** Do **NOT** modify M4 casually. It is frozen. The declaration-extent
  gap is deliberate and disclosed; the correct fix is a scoped **M4.1 Source Span Metadata** effort,
  not an ad-hoc patch.

### M5 — Semantic Analysis · **Validated**
- **Purpose.** Symbols, scopes, types, resolution.
- **Current implementation.** **[MEASURED]** 154/154 TUs analysed; type-ref 100%, symbol 96%,
  member/call **~75%**.
- **[FACT] Important and non-obvious:** M5 **already binds every `Member` expression to its field
  `Symbol`** (`Semantic/src/analyzer.cpp` ~L346-352, `model_->bind_ref(e, f)`). Downstream code
  should call `sema_.ref_of(memberExpr)` rather than re-walking struct layouts. This fact is what
  made `resolve_lvalue` small (§3.2).
- **Remaining work.** ~25% of member/call sites unresolved. Field `Symbol::type` is **not always
  populated**; the type may only exist on `Symbol::decl->type`. Read both.
- **Known risks.** **[OPINION]** The 25% unresolved member/call rate is under-investigated and is
  the most likely place for a future silent-wrong-answer bug.

### M6 — Program Analysis · **Validated**
- **Purpose.** Call graph, CFG, global read/write sets, indirect calls, reachability, external
  classification.
- **Current implementation.** **[MEASURED]** Direct-call 100%, CFG 100%, 7352 externals classified
  across the corpus.
- **Remaining work.** **[FACT]** `GlobalInfo` is **per-symbol, not per-field**. It records that
  `sccm_context` is written; it does **not** record which member. Any plan that assumes per-member
  global analysis is wrong (this mistake was already made once — see §9.4).
- **Known risks.** Low.

### M7 — Harness Generation · **Implemented** (not Validated on real ECU code)
- **Purpose.** Emit stubs + driver + compat + runtime.
- **Current implementation.** **[MEASURED]** 100% driver generation across the corpus; ~186k stubs.
  **[MEASURED]** Harness **builds** with `tricore-elf-gcc` and **executes** on host `cl.exe` — for
  small/synthetic CUTs, with stub counters, param capture, configurable returns and deterministic
  globals all verified.
- **Remaining work.** **[FACT]** A harness generated from a real ECU TU (`uds_process`) does **not**
  compile. See §4.6. Compat (§3.4) is the designed fix.
- **Known risks.** **[FACT]** Stubs are part of M7. There is **no separate stub module**.

### M8 — Test Strategy · **Validated**
- **Purpose.** Produce a **Test Plan** — how to test a function, and why. Not code.
- **Current implementation.** **[MEASURED]** 8042 plans, 28.7k requirements across the corpus.
  Boundary/switch/null/enum extraction; oracle classification (auto/stub/user/unknown) **with a
  stated reason**.
- **[FACT]** M8 is now the **single authority on drivability** via `resolve_lvalue` (§3.1, §3.2).
- **Remaining work.** `Subscript` (`a[i]`) is deliberately **not** drivable (see §3.2). Loop-bound
  requirements are not drivable. `looks_error_name` (`strategy_engine.cpp`) is still Ident-only.
- **Known risks.** **[OPINION]** Low now; this module was the prime suspect for the "1 test" bug and
  was ultimately proven **not** to be the root cause (§9.1).

### M9 — Test Generation · **Validated**
- **Purpose.** Test Plans → compilable, runnable multi-test harness.
- **Current implementation.** **[MEASURED]** 16,606 tests generated across the corpus with 100%
  traceability; a verified suite runs on host (13/13 pass).
- **Remaining work.** Bound to the harness-compile blocker for real ECU TUs.
- **Known risks.** Low.

### M10 — Test Model · **Validated**
- **Purpose.** The canonical, versioned `TestCase`/`TestProject`. **The generated C is a rendering
  of the model, not the product.**
- **Current implementation.** **[FACT]** Schema v2 (v1 loads unchanged; additive migration).
  **[FACT]** `InputValue::Kind` is `{Parameter, Global}` and has been since M10 — the model could
  always express "drive a global"; M8 simply never produced one (§4.5).
  **[FACT]** The renderer assigns globals **textually** (`target = (type)(value);`), which is why a
  member path like `ctx.state` renders correctly with **no renderer change**.
- **Remaining work.** Model gaps: call-count operator (`>= 1`), must-not-be-called tri-state, stub
  argument expectations, non-integer stub returns.
- **Known risks.** **[FACT]** The builder must **NOT** re-derive drivability. It used to, and the
  two opinions disagreed (§4.4). That code is deleted. Do not reintroduce it.

### M11 — Oracle & Verification · **Validated**
- **Purpose.** Golden (record/replay), user, and spec oracles; verification; regression; history.
- **Current implementation.** **[MEASURED]** Golden replay 13/13; regression run produced 10 fails /
  10 regressions as designed.
- **[FACT] Principle:** *Regression ≠ Correctness.* Encoded in `OracleSpec::Kind`.
- **Remaining work.** Not surfaced in UI.

### M12 — Compiler Validation (TASKING `ctc`) · **In Progress (blocked)**
- **Purpose.** Validate against the real licensed TASKING toolchain.
- **Current implementation.** **[FACT]** Skeleton backend. `avail=0`.
- **[FACT] STANDING CONSTRAINT — DO NOT VIOLATE:** the TASKING licence / `TASKING_RUN_STAMP` must
  **never** be forged or bypassed. The backend must return structured errors when unavailable and
  **never fake success**. Only sanctioned compilers: host MSVC `cl.exe`, `tricore-elf-gcc`
  (cross, build-only), and licensed `ctc.exe` under M12.
- **Remaining work.** Everything. Requires a licence.

### M13 — Coverage · **Implemented**
- **Purpose.** Source-level statement/branch/decision/condition coverage.
- **Current implementation.** **[FACT]** Plain-C probes that survive `ctc`. **[MEASURED]** A boundary
  CUT reached 100% stmt/decision/branch. Coverage attaches to `TestCase`.
- **[FACT]** There is **NO MC/DC**. Do not claim it.
- **Remaining work.** Not surfaced in UI; never run over the real corpus.

### M14 — Expansion · **Implemented**
- **Purpose.** Iterative coverage-driven gap closing.
- **Current implementation.** **[MEASURED]** 0% → 100% (+4 tests) on `classify`. Justified,
  deduplicated, stop-reasoned.
- **Remaining work.** Never exercised on real corpus.

### M15 — Selection & Minimization · **Implemented**
- **Purpose.** Verification-aware minimization.
- **Current implementation.** **[MEASURED]** 11 → 8 tests with coverage/requirements preserved;
  invariants gate the reduction.
- **Remaining work.** Never exercised on real corpus.

### M16 — Reporting · **Implemented**
- **Purpose.** Traceability matrix + certification report. **Pure consumer.**
- **Current implementation.** **[MEASURED]** Built from a **reloaded** project (proves persistence
  round-trip). 3045 tests in that exercise.
- **Remaining work.** Not wired to UI.

### M17 — Execution Platform · **Implemented**
- **Purpose.** Pluggable backends running the SAME `TestProject`, selected by capability.
- **Current implementation.** **[MEASURED]** from the live suite:
  ```
  backend[0] = host-msvc     avail=1 caps=0xf  MSVC (cl.exe via vcvars64)
  backend[1] = gcc           avail=1 caps=0x9  tricore-elf-gcc 11.3.1 (AURIX GCC)
  backend[2] = tasking-ctc   avail=0 caps=0x3
  ```
  **[FACT]** `gcc` here is `build=1 exec=0 cov=1` — it is a **cross** compiler: it builds the harness
  but **cannot execute on host**.
- **Remaining work.** Not wired to the UI. No target/simulator backend.
- **Known risks.** Contract is frozen. TASKING skeleton must never fake.

### M18A — UI Integration · **Implemented**
- **Purpose.** WinForms workspace over the Public Engine API.
- **Current implementation.** **[FACT]** Single-workspace UI (VectorCAST-like), no tab-per-phase.
  Explorer + Function Workspace (Plan / Requirements / Dependencies / Generated Tests / Source).
  Shows real plans, recommended values, and rationale from the engine.
- **Remaining work.** Run/execution, coverage, reports, persistence are **not** wired.
  Source tab is an honest placeholder (see §4.7 / §5).

---

# SECTION 3 — Architecture Decisions (Frozen)

## 3.1 Single Authority Principle
- **Decision.** For any semantic question, exactly **one** module decides. Others consume the
  verdict. Concretely: **M8 Strategy decides drivability**; M10 Builder consumes it.
- **Reason.** **[FACT]** Two independent implementations of the same predicate silently diverged and
  destroyed output (§4.4). They cannot be kept in agreement by review.
- **Alternatives rejected.** "Keep both but add tests" — rejected: the divergence is structural, and
  a member path like `ctx.state` has no name the builder could even look up.
- **Future implications.** If a module needs a semantic verdict it cannot compute, the verdict must
  be **carried in the data** (see `TestRequirement::target_kind`, `target_type_text`), not recomputed.

## 3.2 `resolve_lvalue()` / `DrivableRef`
- **Decision.** `StrategyEngine::resolve_lvalue(const Expr*) -> DrivableRef` is the **only** entry
  point for "can a test drive this?". It handles `Paren`, `Ident` (parameter or global), and
  `Member` (`.` and `->`, arbitrarily nested).
- **Reason.** **[FACT]** Drivability previously meant "is this an Ident that happens to be a
  parameter". Any function with no parameters, or one branching on a global or context-struct
  member — i.e. **most embedded code** — produced exactly one test.
- **[FACT] `Subscript` (`a[i]`) is deliberately excluded.** Driving it needs array-type handling this
  module has not verified, and a wrong target would write the wrong memory. **Undrivable is honest;
  wrong is not.**
- **Alternatives rejected.** Extending `plan_inputs` over M6 globals — rejected on evidence: M6
  `GlobalInfo` is **per-symbol, not per-field**, so it cannot help struct-typed globals (§9.4).
- **Future implications.** A global's drivability may eventually depend on its Compat classification
  (e.g. `__sfr` hardware registers). `assignable()` is the **single seam** where that would attach.

## 3.3 CompilerProfile owns target semantics
- **Decision.** **CompilerProfile (M1)** owns construct definitions, syntax, dialect metadata **and
  target semantics needed for analysis** (alignment/layout for M3, scalar widths, standard headers).
  It must **NOT** know about hosts, our taxonomy, or policy.
- **Reason.** Analysis needs target truth long before anything executes.
- **Future implications.** **[OPINION]** Most future "engine bugs" will be profile gaps. Check the
  profile before suspecting the analysis.

## 3.4 Host Compatibility Architecture (FROZEN — designed, NOT implemented)
- **Governing principle.** ***"Never silently neutralize behaviour without an explicit host model."***
- **Ownership.**
  - **Compat** (new peer module, depends only on Core + Profile) owns two things:
    1. **Semantic Classification**: construct → *Placement · Layout · Ordering · Arithmetic ·
       Behaviour · HardwareAccess · MemoryModel*
    2. **Compatibility Policy**: kind → *PASS_THROUGH · HOST_EMULATION · HOST_STUB ·
       HOST_APPROXIMATION · ERROR · UNSUPPORTED*
  - **Generation (M7)** emits the compat header **from Compat's decisions**.
  - **Execution (M17)** owns the **CUT-purity guard**, Build Status, and feeds M16.
  - **Host Backend (M17)** owns concrete host expansions only.
- **Dependency diagram.** `Core → Profile → Compat → {Generation, Execution → HostBackend}`. Acyclic.
- **Frozen classification table.**
  | Construct | Class |
  |---|---|
  | `volatile`, `const` | **PASS_THROUGH** (never touch) |
  | `__near`/`__far`/`__a0/1/8/9`/`__mcsram`/`__share`/`__clone`/`__private0-7`/`SHARED_MEM_SEC_PRE|SUF` | **HOST_STUB** (placement) |
  | `__align(n)`, `__attribute__((packed))`, `#pragma pack`, `_Pragma`, barriers | **HOST_EMULATION** |
  | `__sfr`/`__sfrbit16|32|64`, `__asm` **outside** CUT, `__interrupt` | **HOST_APPROXIMATION** ⚠ (must be reported) |
  | `__sat`/`__circ`, `__asm` **inside** CUT, consumed intrinsics | **ERROR / UNSUPPORTED** |
- **Invariants (mandated, do not relax).**
  - **Default = ERROR.** Unknown constructs never silently pass.
  - **CUT-purity guard is implemented BEFORE any host approximations.**
  - Every `HOST_APPROXIMATION` is surfaced in Build Status and M16 reporting.
  - HOST_STUB requires the word "placement" in its justification.
- **Status.** **[FACT]** Designed and frozen. **Not implemented.** Treat as immutable unless
  implementation proves a contradiction; if it does, **stop, document, and propose the smallest
  change** — do not redesign.
- **Expected contradiction to watch for.** **[HYPOTHESIS]** If Generation needs a construct's *host
  spelling* while Execution owns the Host Backend, that implies `Generation → HostBackend`, which the
  diagram forbids. Smallest fix: a `HostExpansionTable` interface **owned by Compat** and *populated*
  by the backend. Invert that one seam; do not redesign.

## 3.5 Generated standard headers (IMPLEMENTED)
- **Decision.** M1 **generates** the target's `stdint.h` / `stddef.h` / `stdbool.h` from its own
  `ResolvedAbiModel`, materialised on disk once per profile, added as a **system include dir**.
- **Reason.** **[FACT]** A profile that models a compiler but not that compiler's basic types is
  incomplete. See §4.2 — this was the true root cause of the "1 test" symptom.
- **Alternatives rejected.**
  - *Virtual files via `SourceManager::add_virtual_file`* — rejected: `#include` resolution searches
    disk, so this would require modifying **M4 (frozen)**. Also, Execution will later hand this same
    directory to a **real compiler**, which cannot read our in-memory buffers. Disk serves both.
  - *Ship hand-written headers* — rejected: guessed widths in a tool that computes layout and
    boundary values would produce confident wrong tests.
- **Honesty rule encoded.** If the target has no type of a given width, the typedef is **omitted**
  with a comment. **`wchar_t` is deliberately not defined** — the resolved ABI does not state its
  width, and guessing would mistype every wide-char declaration. Code needing it fails **visibly**.
- **Location.** `Profile/src/standard_headers.cpp`; output at
  `%TEMP%\candoit\profile_include\<profile-id>\` (e.g. `.../tasking/tc1.8/`).

---

# SECTION 4 — Problems Solved

### 4.1 The "29 types" / "6 enums" problem
- **Problem.** The Analyze Types view reported 29 types, then 6 enums, for a corpus with hundreds.
- **Root cause.** **[FACT]** Two independent bugs: (a) **no include resolution** — the facade used
  `add_virtual_file` with no include dirs, so headers were invisible; (b) the tag collector was
  gated on the wrong field (`tag->type->kind != TypeKind::Tag`), which rejected everything.
- **Evidence.** Corpus grep: **424 `typedef enum`**.
- **Fix.** Added real include-dir resolution; classified tags by `SymbolKind`; classified typedefs by
  their **underlying** type (catches anonymous `typedef enum`).
- **Verification.** **[MEASURED]** enums 6 → **430**.

### 4.2 Unresolved standard typedefs — **the true root cause of "one test per function"**
- **Problem.** Functions driven by globals/struct members generated exactly **1** test.
- **Root cause.** **[FACT]** `stdint.h` was never found (the ECU tree does not carry it). Therefore
  `uint16_t`/`uint32_t` were **never declared**. Every scalar field's type was a `Typedef` with **no
  resolution**. `StrategyEngine::strip()` only advances while `t->resolved && t->resolved->type`, so
  it **stalled on the Typedef**. `assignable()` then correctly refused to drive an unresolved type →
  no target → no values → all requirements collapsed into one "nominal" test.
- **Evidence.** **[MEASURED]** Preprocessor corpus sweep reported `distinct unresolved: 8` including
  `stdint.h, stddef.h, stdbool.h, string.h, stdlib.h, math.h`. Diagnostic output showed
  `strip_kind=1` (Typedef) with `assignable=0` for
  `sccm_context.sccm_stat_data.SASFunctionAllowedList`. Supplying headers flipped it to
  `strip_kind=0` (Builtin), `assignable=1`.
- **Natural experiment that confirmed the mechanism.** The canary
  `sccm_check_AllowedFunc_Status` **worked** (9 tests) *because* its parameter is
  `sccm_SAS_function_allowed_e` — a **project** typedef that resolves. Same code path, different
  header availability, opposite outcome.
- **Fix.** §3.5 — M1 generates the headers from its own ABI.
- **Verification.** **[MEASURED]** `sccm_assignDefaultValues`: **1 → 28 tests**; canary unchanged at
  **9**; full suite **3143/0**.

### 4.3 Member path resolution
- **Problem.** Requirements printed `boundary around if condition 'expr == 0'` — the engine could not
  name what it was testing.
- **Root cause.** **[FACT]** `analyze_condition` only handled `ExprKind::Ident`; `Member` fell to
  `default:`.
- **Fix.** `resolve_lvalue` walks the Member spine for the **text path** and asks **M5** for the
  **type** (M5 already bound it — §M5).
- **Verification.** **[MEASURED]** Requirements now read
  `boundary around if condition 'sccm_context.sccm_config_data.sasPropMsgID == 0'` — nested two
  levels deep.

### 4.4 The original "1 test" bug — duplicate drivability authority
- **Problem.** Every function generated exactly one test.
- **Root cause.** **[FACT]** `settable()` in `TestModel/src/builder.cpp` did **not strip typedefs**,
  while `StrategyEngine::strip()` did. M8 derived 8 enumerators for a `typedef enum` parameter; M10
  judged the same parameter undrivable. **The two halves of the engine disagreed.** Embedded code
  typedefs nearly every enum, so this hit almost everything.
- **Fix.** Initially: strip typedefs in `settable()` (1 → 9 tests). Finally: **delete `settable()`
  entirely**; M8 is the single authority (§3.1).
- **Verification.** **[MEASURED]** canary 1 → 9; still 9 after the full refactor (regression canary).

### 4.5 Driving globals required no model change
- **Problem.** Assumed the canonical model would need a schema change to express "drive a global".
- **Finding.** **[FACT]** It did not. `InputValue::Kind::{Parameter, Global}` already existed,
  already serialized, and `renderer.cpp` already emitted `target = (type)(value);` — **textually**,
  which handles `ctx.state` with **zero renderer changes**.
- **One required fix.** **[FACT]** The global path did not special-case `NULL`/`valid` the way the
  parameter path did, so a pointer global would render uncompilable `(T)(valid)`. Now mirrored.

### 4.6 Harness compile experiment on a real ECU TU (`uds_process`)
- **Problem.** Unknown whether a generated harness could compile against real ECU code at all.
- **Result.** **[MEASURED]** It **failed**, with exactly three classes of error — **all pre-existing
  environment/header debt, none from generated code**:
  - `C1083` cannot open `uds.h`
  - `C4235` `__asm` not supported (`sp_intrinsics.h:94`)
  - `C1189` `#error OS_CFG.H` (`sp_osapi.h:499`)
- **Measured construct census for `uds.c`** (25,249 bytes; 24 headers; **140,192-byte** partial `.i`):
  | Construct | Count |
  |---|---|
  | `__asm` | **358** (in `sp_intrinsics.h`, `IfxCpu_IntrinsicsDcc.h`) |
  | `#pragma` | 55 |
  | `__attribute__` | 45 |
  | `__sfr` | 27 |
  | `__far` | 23 |
  | `_Pragma` | 8 |
  | `__interrupt` | 7 |
  | `__align` | 3 |
  | `__near` | 2 |
- **Fix.** Not fixed. This is what **Compat** (§3.4) exists to solve.
- **[FACT] This measurement killed a proposal.** "Option A" (treat `__asm` as a directive) was
  **disproven by measurement**: 358 occurrences, non-directive. The decision went to Option B on
  evidence, not elegance.

### 4.7 Static-visibility assumption (verified, did not bite)
- **[FACT]** `sccm_context` is declared
  `SHARED_MEM_SEC_PRE static sccm_context_st sccm_context SHARED_MEM_SEC_SUF;` — i.e. `static`.
  The renderer embeds `cut.source` **textually** (`renderer.cpp` ~L131), so the harness sits in the
  same TU and **can** assign it. The top risk did not materialise.

---

# SECTION 5 — Known Outstanding Issues

## Architectural

**A1. Compat module not implemented.** *(Confidence: high)*
- **Understanding.** Fully designed and frozen (§3.4). Nothing written.
- **Root cause.** Deprioritised in favour of drivability (a wrong-answer bug beats a
  loud-failure bug — §9.5).
- **Next action.** Implement in the frozen order: Compat skeleton (inert) → taxonomy + policy tables
  with `classify_or_error()` defaulting to ERROR → **CUT-purity guard** → approximation reporting →
  host expansions + regenerate compat header. Gate: the host compiler reaches our driver/test code
  instead of dying in ECU headers.

**A2. M6 `GlobalInfo` is per-symbol, not per-field.** *(Confidence: high — [FACT])*
- **Next action.** None required today. **Record it** so nobody again designs a feature assuming
  per-member global analysis (§9.4).

## Implementation

**I1. `Subscript` not drivable.** *(Confidence: high — deliberate)*
- **Next action.** Only if evidence shows it matters. Verify `TypeKind::Array` handling first.

**I2. `looks_error_name` is Ident-only.** *(Confidence: medium)*
- A `return ctx.err;` error-path will not be classified. Low impact. **[HYPOTHESIS]**

**I3. Model gaps.** call-count operator (`>= 1`), must-not-be-called tri-state, stub argument
expectations, non-integer stub returns. *(Confidence: high — all known absent)*

## Validation

**V1. M5 member/call resolution is ~75%.** *(Confidence: high — [MEASURED])*
- **[OPINION]** This is the most likely home of the next silent-wrong-answer bug. The other 25% are
  currently invisible.
- **Next action.** Census what fails to resolve and why, before trusting member-driven tests broadly.

**V2. M13/M14/M15/M16 never exercised on the real corpus.** *(Confidence: high)*
- All are unit/snippet-proven only. See §9.3.

## Execution

**E1. No harness from a real ECU TU has ever executed.** *(Confidence: high — [FACT])*
- Blocked by A1.

**E2. `tricore-elf-gcc` is `exec=0`.** *(Confidence: high — [FACT])*
- It is a cross compiler. It builds; it cannot run on host. Host execution is MSVC-only today.

## Coverage

**C1. Coverage is implemented but not surfaced and never run on the corpus.** *(Confidence: high)*

## UI

**U1. Source viewer cannot show function bodies.** *(Confidence: high — [FACT])*
- **Root cause.** M4 records only a single token span per declaration (§M4). `SourceAvailable` is
  computed (`SourceBytes > 2 && SourceLine > 0`) and comes back **false**.
- **[FACT] MANDATE:** never fabricate line numbers or source slices. Show the filename or
  "Line unavailable". This is a disclosed limitation, not a bug to paper over.
- **Next action.** Scoped **M4.1 Source Span Metadata**, which requires unfreezing M4. Do not
  freelance it.

**U2. Run / coverage / reports / persistence not wired to the UI.** *(Confidence: high)*

## CompilerProfile

**P1. TASKING scalar facts are `Documented`, not `Verified`.** *(Confidence: high)*
- Promotion requires a **licensed `ctc`** + a `TaskingDwarfBackend`. `tricore-elf-gcc` **cannot**
  promote them (wrong ABI — §M3).

**P2. `wchar_t` not modelled.** *(Confidence: high — deliberate, §3.5)*

## Harness

**H1. `string.h` / `stdlib.h` / `math.h` remain unresolved.** *(Confidence: high — [MEASURED])*
- These are mostly **functions**, which already become stubs — so they did not block drivability.
- **[HYPOTHESIS]** They are the likely cause of the **153 externals with "no prototype"**. Fixing
  them may improve stub generation for free. **Not verified.**

---

# SECTION 6 — Validation Status

| Claim | Status | Evidence |
|---|---|---|
| Native suite passes | **Proven** | **[MEASURED]** 3143 passed / 0 failed, exit 0, ~13 min |
| Standard-headers change causes no regression | **Proven** | Full suite green after the change |
| Canary `sccm_check_AllowedFunc_Status` = 9 tests | **Proven** | **[MEASURED]** stable across the whole refactor |
| `sccm_assignDefaultValues` = 28 tests | **Measured** | **[MEASURED]** was 1; 33 requirements exist, 28 become tests |
| M4 parses 100% of SAS_ECU | **Proven** | 154/154 TUs |
| M5 analyses 154/154 TUs | **Proven** | type-ref 100%, symbol 96%, member/call ~75% |
| M6 direct-call 100%, CFG 100% | **Proven** | 7352 externals classified |
| `StandardCLayout` == real compiler | **Proven** | DWARF cross-check vs `tricore-elf-gcc`, ABI derived **empirically** |
| Generated harness **builds** (small CUT) | **Proven** | `tricore-elf-gcc` build test in suite |
| Generated harness **builds** (real ECU TU) | **Disproven** | §4.6 — fails in ECU headers |
| Generated tests **execute** (small CUT) | **Proven** | host MSVC; 13/13 |
| Generated tests **execute** (real ECU TU) | **Not verified** | blocked by the above |
| Coverage instrumentation works | **Measured** | 100% stmt/decision/branch on a boundary CUT only |
| Coverage on real corpus | **Not verified** | never run |
| M14/M15/M16 behaviour | **Measured** | synthetic only |
| TASKING `ctc` acceptance of our harness | **Not verified** | no licence; **must never be faked** |
| TASKING scalar ABI facts | **Hypothesis (Documented)** | needs licensed `ctc` to promote |
| 153 externals fixed by std headers | **Hypothesis** | untested |

**[FACT] The critical asymmetry:** a green `tricore-elf-gcc` build says the generator produced valid
C that a **GCC-family TriCore** compiler accepts. It does **not** say `ctc.exe` would accept the same
bytes. Do not conflate these.

---

# SECTION 7 — Technical Debt

| Rank | Item | Notes |
|---|---|---|
| **Critical** | **`native/` is untracked in git** | **[FACT]** `git status` shows `?? native/`. The entire engine is outside version control. This already cost real time: I could not isolate my own diff, and I reached a wrong conclusion from a **stale binary** that source control would have made obvious. M20 is fundamentally an attribution exercise; attribution without VCS is guesswork. |
| **Critical** | **Harness does not compile for real ECU TUs** | §4.6 / A1. Blocks execution, coverage, and every downstream claim on real code. |
| **High** | **Compat module unimplemented** | Designed + frozen. The fix for the above. |
| **High** | **M5 member/call ~75%** | The invisible 25%. Most likely next silent-wrong-answer source. |
| **High** | **M13–M16 never run on real corpus** | Snippet-validated only (§9.3). |
| **Medium** | **M4 declaration spans** | Blocks source viewer + declaration slicing. Needs scoped M4.1. |
| **Medium** | **Host execution is MSVC-only** | `tricore-elf-gcc` is `exec=0`. |
| **Medium** | **UI not wired to run/coverage/reports** | M18 remainder. |
| **Medium** | **Include dirs guessed by directory scan** | No `compile_commands.json` ingestion. **[HYPOTHESIS]** may mask missing paths. |
| **Low** | **`Subscript` undrivable** | Deliberate. |
| **Low** | **`looks_error_name` Ident-only** | Deliberate-ish; low impact. |
| **Low** | **`wchar_t` unmodelled** | Deliberate (§3.5). |

---

# SECTION 8 — Current Metrics (regression baseline)

**[MEASURED]** Record the date; these are point-in-time. Snapshot: **2026-07-15**.

## Engine
| Metric | Value |
|---|---|
| Engine version | v0.1.0 (debug) |
| Public ABI | **1.9** |
| Native tests | **3143 passed / 0 failed** (exit 0, ~13 min) |
| Compiler profiles | **2** — `standard-c`, `tasking/tc1.8` |
| Execution backends | **3** — `host-msvc` (avail=1, caps=0xf), `gcc` (avail=1, caps=0x9), `tasking-ctc` (avail=0, caps=0x3) |
| TestModel schema | **v2** (v1 loads unchanged) |

## SAS_ECU corpus (TriCore TC33A steering angle sensor)
| Metric | Value |
|---|---|
| Translation units | **154** |
| Files | **440** |
| Functions | **1,929** |
| Globals | **1,248** |
| Types | **4,708** |
| `typedef enum` | **424** (classified enums: **430**) |
| Externals | **776** (**623** generatable, **153** no prototype) |
| External breakdown | iLLD **185** / Project **566** / Toolchain **18** / StdLib **7** |
| Externals classified (M6) | **7,352** |
| Test plans (M8) | **8,042** |
| Requirements (M8) | **28,700** |
| Generated tests (M9) | **16,606** (100% traceability) |
| Stubs (M7) | **~186,000** |
| Driver generation | **100%** |

## Canary / focus functions
| Function | Tests | Note |
|---|---|---|
| `sccm_check_AllowedFunc_Status` | **9** | **REGRESSION CANARY.** Enum parameter, 8 enumerators + nominal. If this changes, something broke. |
| `sccm_assignDefaultValues` | **28** | Was **1**. 33 requirements; 28 drivable. Globals/member-driven. |
| `sccm_init` | **1** | **[FACT]** Not everything expands. No drivable conditions. Expected. |

## `uds.c` construct census
See §4.6 table. `uds.c` = 25,249 bytes, 24 headers, 140,192-byte partial `.i`.

## Key paths
| Thing | Path |
|---|---|
| `tricore-elf-gcc` | `C:/Infineon/AURIX-Studio-1.10.36/tools/Compilers/tricore-gcc11/bin/tricore-elf-gcc.exe` (11.3.1, AURIX GCC) |
| Host GCC (installed 2026-07-15 for M20) | `C:\Users\sahil\AppData\Local\Microsoft\WinGet\Packages\BrechtSanders.WinLibs.POSIX.UCRT_*\mingw64\bin` (16.1.0; has `gcc`, `cpp`, `objdump`, `ar`, **`gcov`**) |
| Generated profile headers | `%TEMP%\candoit\profile_include\<profile-id>\` |
| MSBuild | `C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe` |
| SAS_ECU corpus | `C:\Users\sahil\Documents\Codex\SAS_ECU-PV1_BOARDV6_V61_WithSecurity (1)\SAS_ECU-PV1_BOARDV6_V61_WithSecurity` |

## Build notes (will waste your time if you don't know them)
- **[FACT]** There is **no native `.sln`**. Build individual `.vcxproj` files. The only `.sln` is the
  WinForms app.
- **[FACT]** `EngineCli` is **ABI-only by design** — it links `Engine.dll`, not engine internals.
  Changing Strategy/TestModel requires **`Engine.vcxproj` to relink**, not just EngineCli.
- **[FACT]** A running `NativeTests.exe` **locks `Engine.dll`** → `LNK1168`. Kill it before building.
  A filtered build log (`Select-String ": error"`) will **hide** `LNK1168` and you will silently test
  a **stale binary**. This happened. See §9.6.
- **[FACT]** The app loads **Debug** or **Release** Engine.dll — rebuild the config the app runs.
- **[FACT]** The native suite takes **~13 minutes** and is CPU-bound. It is **not** hung.

---

# SECTION 9 — Lessons Learned

These are the highest-value part of this document. They are all things that were **believed
confidently and were wrong**.

### 9.1 Strategy was not the bug
The "one test per function" symptom looked exactly like a Strategy defect and was hunted there for a
long time. **Strategy was behaving correctly all along** — it refused to drive types it could not
resolve. The real cause was a **missing `stdint.h`** two layers below. *Lesson: a module that
correctly refuses to act on bad input looks identical to a module that is broken.*

### 9.2 A missing header propagated all the way into test counts
`stdint.h` → `uint16_t` → unresolved `Typedef` → `strip()` stalls → `assignable()` false → no target →
1 test. **Six layers.** *Lesson: trace the chain to a mechanism; do not stop at the module where the
symptom appears.*

### 9.3 Validation on snippets is insufficient — the root cause of most bugs
**[FACT] The single most important structural insight:** M4–M6 were **corpus-validated**; M8–M10 were
**snippet-validated** (`int limit(int speed){...}`). Every real-code idiom — typedef enums, member
expressions, context structs, headers — broke downstream **silently**. M13/M14/M15/M16 are *still*
snippet-validated (§V2). *Expect the same class of bug there.*

### 9.4 M6 GlobalInfo is per-symbol — a design was proposed on a false premise
A `plan_inputs`-over-globals design was proposed and **had to be retracted**: M6's `GlobalInfo` is
per-symbol, so it cannot help struct-typed globals. *Lesson: verify the data model before designing
against it.*

### 9.5 Wrong-but-silent beats missing-but-loud, when prioritising
Faced with (a) a harness that will not compile — fails loudly, and (b) an engine reporting 1 test
when the truth is 33 — silent and confident, **(b) was correctly prioritised**. A tool that does not
compile yet is immature; a tool that quietly under-reports test requirements is *untrustworthy*, and
for a certification-adjacent product that is unrecoverable.

### 9.6 Three concrete measurement failures — do not repeat these
- **[FACT] Buffered stdout produced a false diagnosis.** A hang was confidently attributed to "M3
  bit-field layout" based on the last line of a redirected log. The log was **lagging**. After a clean
  rebuild the stall moved to M4. **There was no hang at all** — the suite is just slow (~13 min).
  *Never diagnose from a possibly-buffered tail.*
- **[FACT] A stale binary produced a false conclusion.** A fix was declared "didn't work" while
  testing an **EngineCli that never relinked** because `LNK1168` was hidden by a filtered build log.
  *Always verify the binary timestamp before trusting a negative result.*
- **[FACT] A too-narrow search produced a false claim.** "GCC is absent, M3/M7 validation is silently
  skipping" was **wrong** — `tricore-elf-gcc` was installed at an AURIX path all along, and those
  tests were **running and passing**. The probe only checked `PATH` and guessed roots. *Check how the
  code finds a thing before claiming the thing is missing.*

### 9.7 A grep can produce a false confirmation
An early claim of "6 enums" was "verified" by a regex that required `{` on the same line. The codebase
uses **Allman style**. The real count was **424**. *A grep that confirms your hypothesis deserves more
scrutiny than one that refutes it.*

### 9.8 The canonical model was already ahead of the producers
`InputValue::Kind::Global` and textual global rendering **already existed**. The feature "drive a
global" needed **no** schema, serialization, ABI, or renderer change — only a producer that emitted
one. *Lesson: read the model before assuming it needs extending.*

### 9.9 Measurement killed an elegant idea
"Option A" for `__asm` handling was **disproven by counting**: 358 occurrences, non-directive. *The
principle "recommend on measurement, not elegance" earned its keep.*

---

# SECTION 10 — Recommended Restart Plan

**Assumes GCC/FreeRTOS (M20) work has happened in the interim.**

### Step 0 — Before anything (Critical)
1. **Get `native/` into git.** Nothing below is safely attributable without it.
2. Rebuild all native projects; run the full suite. **Expect `3143 passed / 0 failed`.**
   If not, diff against §8 before touching anything.
3. Check the canary: `sccm_check_AllowedFunc_Status` must generate **9** tests;
   `sccm_assignDefaultValues` must generate **28**.

### Step 1 — Implement Compat + CUT-purity guard (unblocks everything)
Follow §3.4's frozen order **exactly**:
1. `Compat/` skeleton — new vcxproj + GUID, references **Core + Profile only** (the compiler enforces
   the layering). Inert. Gate: suite still green.
2. Taxonomy + policy tables. `classify_or_error()` **defaults to ERROR** — one function,
   unit-tested first.
3. **CUT-purity guard** (before any approximation). Gate: `uds_process` is **pure** (its `__asm` is in
   headers, not the CUT); a synthetic CUT containing `__asm` is **refused**.
4. Approximation reporting → Build Status → M16. Gate: `uds_process` reports `__sfr ×27`,
   `__asm ×358` **while the build is still red**. *Honesty ships before convenience.*
5. Host expansions + regenerate the compat header **from Compat's decisions**.
   **Gate: the host compiler reaches our driver/test code instead of dying in ECU headers.**

**Expected blockers.**
- `#error OS_CFG.H` (`sp_osapi.h:499`) is **environment configuration**, not a construct — it must
  **NOT** enter the Compat tables. It needs project config.
- `C1083 uds.h` is an include-path problem, not a construct problem.
- Watch for the `Generation → HostBackend` contradiction (§3.4). Invert one seam; do not redesign.

### Step 2 — Execute a real harness
Only possible after Step 1's gate is green. This is the first time any real-ECU test will run.

### Step 3 — Run M13–M16 on the real corpus
They are snippet-validated only (§9.3). **[HYPOTHESIS]** Expect the same class of breakage M8–M10 had.

### Step 4 — Investigate M5's unresolved 25%
Census what fails and why (§V1).

### Step 5 — Opportunistic
- Verify the **153 no-prototype externals** hypothesis (§H1) — cheap, possibly free win.
- M4.1 Source Span Metadata (unfreezes M4 — scope it deliberately).

### Dependencies
```
git tracking ─┐
              ├─> Compat + CUT-purity guard ─> real harness compiles ─> execution ─> coverage on corpus ─> M14/M15/M16 on corpus
M4.1 ─────────┴─> source viewer            (independent of the above)
```

---

# SECTION 11 — Relationship with GCC (M20)

### Why GCC work is being started
**[FACT]** TASKING `ctc` is **licence-gated and unavailable**, so the most authoritative validation
signal for TASKING is permanently out of reach. GCC is mature, fully documented (`gcc.pdf`), and
pairs with a real industrial corpus (FreeRTOS). **TASKING is not abandoned** — it is no longer the
*primary validation platform*.

### What GCC is expected to validate
Whether the **architecture** is fundamentally correct when exercised against a mature compiler and a
real codebase, across the complete pipeline: Parse → Analyze → Generate → Build → **Execute** →
**Coverage**. The last two have never been reachable on real TASKING code.

### What MUST NOT change while working on GCC
- **[FACT]** The **TASKING licence constraint**: `ctc`/`TASKING_RUN_STAMP` must never be forged or
  bypassed; the backend must never fake success.
- **[FACT]** The **frozen Host Compatibility Architecture** (§3.4). GCC work must not redesign it.
- **[FACT]** **M4 remains frozen.** No parser/semantic/span changes for GCC convenience.
- **[FACT]** The **Single Authority Principle** (§3.1) and `resolve_lvalue` as sole drivability entry
  point (§3.2).
- **[FACT]** **Never hardcode GCC assumptions.** Everything flows through CompilerProfile.
- The `tasking/tc1.8` profile and its generated headers must keep working — **the canary (9) and
  `sccm_assignDefaultValues` (28) are the regression detectors.**

### Which TASKING decisions are compiler-independent
**[OPINION]**, but well-founded:
| Decision | Compiler-independent? |
|---|---|
| Single Authority Principle (§3.1) | **Yes** — pure architecture |
| `resolve_lvalue` / `DrivableRef` (§3.2) | **Yes** — C semantics, not dialect |
| CompilerProfile owns target semantics (§3.3) | **Yes** — this is *why* profiles exist |
| Generated standard headers (§3.5) | **Yes, mechanism** — every profile needs them; **No, content** — widths are per-target |
| Canonical model / rendering split | **Yes** |
| Host Compatibility Architecture (§3.4) | **Yes, structure** — the *taxonomy* and *policy* are general; **No, table** — the construct list is TASKING-specific. GCC will need its own rows (`__attribute__`, `asm`, `__builtin_*`). **This is the design working as intended.** |
| `strip()` / typedef resolution | **Yes** |

### What should flow back into TASKING later
**[HYPOTHESIS]** — to be confirmed by M20:
1. **A GccProfile is likely needed** (only `standard-c` and `tasking/tc1.8` exist). Phase 3 will run
   under `standard-c`; **the gap between it and real GCC is the finding**, not a flaw.
2. Anything M20 reveals about **M5's unresolved 25%** applies directly to TASKING.
3. If GCC's corpus breaks **M13–M16**, that confirms §9.3's prediction and the fixes are shared.
4. **Host execution via MinGW GCC** (`exec=1`, ships `gcov`) may give TASKING an independent coverage
   oracle to check M13 against — `tricore-elf-gcc` is `exec=0` and can never provide this.
5. FreeRTOS ships a **`portable/Tasking`** port — a same-corpus TASKING comparison becomes possible
   *if* a licence ever appears.

### The controlled-experiment opportunity
**[OPINION]** FreeRTOS has **both** a `portable/GCC/TriCore_1782` port and `portable/MSVC-MingW`.
Using the TriCore GCC port holds the **target** constant against SAS_ECU while changing the
**compiler** — which cleanly separates "architecture bug" from "CompilerProfile bug" from
"TASKING-only bug". Using the MinGW port gives **execution + coverage**. Both arms are available;
they answer different questions.

---

## Appendix — Standing prohibitions (repeat, because they are easy to lose)

1. **Never forge or bypass the TASKING licence / `TASKING_RUN_STAMP`.** Never fake success.
   Sanctioned compilers only: host MSVC `cl.exe`, `tricore-elf-gcc` (cross, build-only), licensed
   `ctc.exe` (M12).
2. **Never fabricate line numbers or source slices.** If accurate `file:line` is unavailable, show
   the filename or "Line unavailable".
3. **Never invent unsupported features.** There is **no MC/DC**, no debugger, no compound/sequenced
   tests, no change-impact analysis, no go-to-symbol/find-references. Show honestly what does not
   exist.
4. **Default = ERROR.** Unknown constructs never silently pass (§3.4).
5. **Undrivable is honest; wrong is not.** Refusing to drive beats driving the wrong memory.
