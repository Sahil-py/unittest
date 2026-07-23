# FREERTOS_CORPUS_REPORT.md

**M20 Phase 2 — FreeRTOS Kernel as our first industrial GCC corpus.**
Includes the Phase 3 raw evidence this corpus produced (kept separate and clearly labelled).

Date: **2026-07-15** · Engine: v0.1.0 (debug), ABI 1.9 · Profile used: **`standard-c`**

Tags: **[FACT]** observable now · **[MEASURED]** produced by a run · **[HYPOTHESIS]** unverified ·
**[OPINION]** judgement.

---

## 1. Corpus definition

**[FACT]** The FreeRTOS-Kernel repo ships **284 `.c`**, **371 `.h`**, **97 `.S`** across **58 GCC
ports** plus ~20 other toolchain ports. Analysing that tree as-is is meaningless: every port defines
its own `portmacro.h`, so include resolution would silently bind the wrong port.

**Decision.** A minimal, realistic project was staged at
`gcc_compiler_doc/corpus_freertos_mingw/`:

| Area | Contents |
|---|---|
| `src/` | `croutine.c`, `event_groups.c`, `list.c`, `queue.c`, `stream_buffer.c`, `tasks.c`, `timers.c`, `heap_4.c` (MemMang), `port.c` (MSVC-MingW) → **9 TUs** |
| `include/` | FreeRTOS `include/*.h` → **21 headers** |
| `port/` | `portmacro.h` (MSVC-MingW) |
| `config/` | `FreeRTOSConfig.h` (from `examples/template_configuration`) |

**Why the MSVC-MingW port. [OPINION]** It is the only port that **builds *and* runs on this
machine**, which makes the Execution and Coverage rows of Phase 3 reachable. `portable/GCC/TriCore_1782`
also exists and is the better *controlled* comparison against SAS_ECU (same target, different
compiler) — but `tricore-elf-gcc` is `exec=0` (build-only), so it can never fill those rows. Both
arms remain available; they answer different questions.

**Note. [FACT]** `examples/coverity/FreeRTOSConfig.h` also exists and is purpose-built for static
analysis of the kernel without hardware. It was **not** used; the `template_configuration` config was
chosen as the canonical documented default. Switching configs is a cheap future experiment.

### 1.1 Ground truth — THE most important property of this corpus

**[MEASURED]** All 9 TUs compile with real GCC 16.1.0, `-fsyntax-only`:

```
croutine.c      OK (0 warnings)      queue.c          OK (0 warnings)
event_groups.c  OK (0 warnings)      stream_buffer.c  OK (0 warnings)
heap_4.c        OK (0 warnings)      tasks.c          OK (0 warnings)
list.c          OK (0 warnings)      timers.c         OK (0 warnings)
port.c          OK (0 warnings)
```

**9/9 clean, zero errors, zero warnings.**

**[OPINION] This is why FreeRTOS is a better validation corpus than SAS_ECU.** SAS_ECU could not be
compiled at all (see `TASKING_ENGINE_SNAPSHOT.md` §4.6), so every failure was ambiguous: ours, or the
corpus's? Here the corpus is **known-good**. **Any failure our engine produces is unambiguously
ours.** Attribution is free.

---

## 2. Corpus scale

**[MEASURED]** Textual, over the staged scope (9 `.c` + 21 `.h` + `portmacro.h`):

| Metric | Value |
|---|---|
| Files | **31** |
| Total size | **1,490.5 KB** |
| Total lines | **37,022** |
| Largest TU | `tasks.c` **362 KB** |
| Next largest | `queue.c` 130 KB · `stream_buffer.c` 77 KB · `timers.c` 57 KB |
| Smallest | `list.c` 10 KB |

---

## 3. Language construct census

**[MEASURED]** Regex census over the staged scope. Counts are indicative (regexes match comments and
definitions too); treat as **magnitude, not exact**.

| Construct | Count | Note |
|---|---:|---|
| `#define` | **1,410** | |
| `#if` / `#ifdef` / `#ifndef` | **1,503** | |
| `trace*` hooks | **1,542** | over-counted by regex; magnitude is the point |
| `PRIVILEGED_FUNCTION` | **331** | MPU function-attribute macro |
| `configASSERT` | **313** | |
| `static` functions | **83** | |
| `volatile` | **64** | **see §5.2 — this is NOT hardware** |
| `typedef struct` | **44** | |
| `struct` definitions | **31** | |
| function-pointer typedefs | **6** | |
| `portDONT_DISCARD` | **6** | |
| `#pragma` | **6** | |
| `inline` (any) | **4** | |
| `typedef enum` | **3** | |
| `enum` definitions | **3** | |
| `__attribute__` | **3** | |
| `asm` / `__asm` | **0** | in this scope |
| `union` | **0** | |
| `_Pragma` | **0** | |

### 3.1 The headline finding — FreeRTOS stresses a completely different axis than SAS_ECU

**[MEASURED]** Direct comparison:

| Construct | SAS_ECU (TASKING) | FreeRTOS (GCC) |
|---|---:|---:|
| `typedef enum` | **424** | **3** |
| `__asm` | **358** | **0** |
| `__attribute__` | 45 | **3** |
| `__sfr` | 27 | 0 |
| `__far` / `__near` | 25 | 0 |
| `#define` | — | **1,410** |
| `#if`/`#ifdef` | — | **1,503** |

**[OPINION] This is the most important Phase 2 conclusion.** SAS_ECU stresses **compiler
extensions** (placement qualifiers, SFRs, inline asm). FreeRTOS stresses **the preprocessor and
configuration** (1,410 defines, 1,503 conditionals, 1,542 macro hooks) and is almost free of
extensions.

**Consequences:**
1. **The Compat module (frozen, §3.4 of the snapshot) is largely irrelevant to FreeRTOS.** With
   `__asm=0` and `__attribute__=3`, the host-compatibility problem that blocks SAS_ECU barely exists
   here. **[HYPOTHESIS]** FreeRTOS will therefore reach *execution* far sooner than SAS_ECU can.
2. **FreeRTOS will test parts of M4 that SAS_ECU never stressed** — conditional compilation depth,
   macro-heavy code, function-like macro hooks.
3. **[HYPOTHESIS] These two corpora are complementary, not redundant.** Neither alone would have
   found what the other finds. Keep both.

### 3.2 Constructs our engine has likely never seen
**[HYPOTHESIS]** — flagged for Phase 1/4, not verified:
- `PRIVILEGED_FUNCTION` (331) — a macro that expands to a **function attribute** under MPU builds and
  to nothing otherwise. Behaviour depends entirely on configuration.
- `portDONT_DISCARD` (6) — anti-optimisation attribute macro.
- `trace*` hooks (~1,542) — function-like macros, normally empty, user-overridable. **[HYPOTHESIS]**
  These are invisible after preprocessing in the default config, so their real cost to us is zero
  unless a config enables them.
- `portINLINE`, `portFORCE_INLINE` — port-defined inlining control.

---

## 4. PHASE 3 — Engine run on this corpus (evidence only, no fixes)

**Method. [FACT]** Engine run **unchanged**, under the **`standard-c`** profile (no GCC profile
exists — only `standard-c` and `tasking/tc1.8`). Command: `EngineCli analyze <corpus>`.

### 4.1 Frontend / Semantic / Program Analysis

**[MEASURED]**
```
Sources: 9   Include dirs: 5
TUs=9  functions=195  globals=44
structs=59  enums=3  typedefs=55   (types total=117)
project_fns=195  ext_fns=75  ext_globals=2  deps=75
direct_calls=427  indirect_calls=99  reachable=195  call_nodes=270
STUBS (external functions) = 75   signature_known=50  unknown=25
   StdLib 3    Project 72    OS/unknown 0    Toolchain 0    iLLD 0
```

| Phase 3 metric | Result |
|---|---|
| Parse failures | **0** |
| Preprocessing failures | **0** |
| Include failures | **0** |
| TUs analysed | **9 / 9** |
| Unresolved symbols/typedefs/structs/enums | **none reported** |
| CFG generation | OK (reachable=195) |
| Call graph | OK (427 direct, 99 indirect, 270 nodes) |
| Global analysis | OK (44 globals) |

**[OPINION] This is a genuinely strong result and deserves to be stated plainly: our M4/M5/M6
handled a 37k-line, macro-heavy, preprocessor-heavy industrial GCC codebase, under a profile that is
not even GCC, with zero failures.** Against a known-good corpus, that is real evidence the frontend
architecture is sound.

**[HYPOTHESIS] Caveat — absence of reported failures is not proof of correctness.** Our analyze path
reports counts, not a resolution-rate breakdown. M5 is known to resolve only **~75% of member/call**
sites on SAS_ECU and reports no error when it fails. **The 25% is invisible here too.** Do not read
"0 failures" as "100% resolved" — that conflation is exactly the mistake catalogued in the snapshot
(§9.3). **Recommended Phase 4 action:** get a resolution-rate metric before trusting this row.

### 4.2 Strategy — test generation per function

**[MEASURED]** 15 functions sampled across 5 TUs:

| TU | Function | Tests |
|---|---|---:|
| event_groups.c | `prvTestWaitCondition` | **10** |
| tasks.c | `vTaskPlaceOnEventList` | **8** |
| queue.c | `xQueueGenericReset` | **6** |
| queue.c | `uxQueueMessagesWaiting` | **5** |
| list.c | `vListInsert` | **5** |
| queue.c | `prvIsQueueEmpty` | **3** |
| list.c | `uxListRemove` | **3** |
| heap_4.c | `prvInsertBlockIntoFreeList` | **3** |
| tasks.c | `vTaskInternalSetTimeOutState` | **2** |
| list.c | `vListInitialise` | **2** |
| tasks.c | `xTaskIncrementTick` | **1** |
| tasks.c | `vTaskSuspendAll` | **1** |
| tasks.c | `xTaskResumeAll` | **1** |
| timers.c | `xTimerCreateTimerTask` | **1** |
| tasks.c | `uxTaskGetNumberOfTasks` | **0** ⚠ |

**[OPINION]** Healthy distribution — most functions expand to 2–10 tests. This is a **markedly
better** profile than SAS_ECU pre-fix, and confirms the drivability architecture
(`resolve_lvalue` / single authority) generalises beyond TASKING.

---

## 5. Defects this corpus found (evidence, not fixes)

Both are **compiler-independent** — they would affect TASKING equally. Neither was visible on
SAS_ECU, because SAS_ECU's own pathologies masked them.

### 5.1 DEFECT — a function with zero requirements generates **ZERO** tests

**[FACT] Evidence.** `uxTaskGetNumberOfTasks` → `GENERATED 0 test case(s)`.

Plan output:
```
UBaseType_t uxTaskGetNumberOfTasks(void)
  tasks.c:0   branches=0 loops=0 switches=0 bool=0 error_paths=0
  ARGUMENTS (0)
  STUBS NEEDED (0)
  (no TEST REQUIREMENTS section — zero requirements)
```

Source:
```c
UBaseType_t uxTaskGetNumberOfTasks( void )
{
    traceENTER_uxTaskGetNumberOfTasks();
    traceRETURN_uxTaskGetNumberOfTasks( uxCurrentNumberOfTasks );
    return uxCurrentNumberOfTasks;
}
```

**[FACT] Root cause.** `TestModel/src/builder.cpp`: drivable requirements make cases; everything else
accumulates into `nominal`; then `if (!nominal.empty()) { ...create the nominal case... }`.
**If `plan.requirements` is empty, `nominal` is empty, and NO test is created at all.**

**[OPINION] This is worse than the "1 test" bug it resembles.** A trivial, deterministic, perfectly
testable accessor is **silently never exercised**. A user reading the UI sees no test and no reason.
Zero output with zero explanation is the worst failure mode a test tool can have.

**Impact.** Every zero-branch, zero-parameter function in any corpus. **[HYPOTHESIS]** FreeRTOS has
many such accessors (`uxTaskGetNumberOfTasks`, `xTaskGetTickCount`, …); SAS_ECU likely does too — we
never noticed because its functions collapsed to *1*, not *0*.

**Candidate fix. [OPINION]** A CUT with no requirements should still yield one **smoke test**
(call it, assert it does not crash) with an explicit reason such as *"no drivable inputs or
branches; smoke test only"*. This is a **Strategy/TestModel** change; it does **not** touch the
frozen Compat design. Small, low-risk, benefits every profile.

### 5.2 DEFECT — the oracle classifier conflates `volatile` with hardware/SFR

**[FACT] Evidence.** For `uxTaskGetNumberOfTasks`:
```
oracle: user-assertion-required - reads/writes volatile (hardware/SFR) state;
        expected values require domain knowledge, so assertions must be user-provided
```

**[FACT]** `uxCurrentNumberOfTasks` is `volatile UBaseType_t` — a plain scheduler counter in RAM.
There is **no hardware and no SFR** anywhere near it.

**[OPINION] Root cause: a TASKING/ECU-biased heuristic.** In an automotive ECU, `volatile` very often
does mean memory-mapped I/O, so "volatile ⇒ hardware ⇒ user must assert" was a reasonable prior.
**In an RTOS, `volatile` means concurrency** — data shared with an ISR or another task. FreeRTOS uses
it 64 times for exactly that. The heuristic mislabels deterministic, automatically-verifiable
functions as `user-assertion-required`, which **suppresses automatic oracles across the kernel**.

**[HYPOTHESIS]** This will depress oracle quality broadly on FreeRTOS. Not yet quantified — measuring
the oracle-class distribution across all 195 functions is a cheap Phase 4 task.

**[OPINION] This is exactly what M20 was created to find.** It is not a GCC bug, not a parser bug,
and not a Compat bug. It is an **unstated assumption about the domain** that was invisible while we
only ever looked at one corpus. It belongs to **M8 Strategy**, and the fix must flow through
**CompilerProfile** or explicit configuration — *never* hardcoded per-compiler.

---

## 6. Phase 3 rows NOT yet measured

**Honest status. [FACT]** These were not run and must not be claimed:

| Row | Status |
|---|---|
| Generation — stub generation | **Not measured** (75 externals identified; generation not exercised) |
| Generation — driver generation | **Not measured** |
| Harness — buildability | **NOT MEASURED** — no FreeRTOS harness has been compiled |
| Execution — runnable | **NOT MEASURED** |
| Coverage — generated | **NOT MEASURED** |

**[HYPOTHESIS]** Because `__asm=0` and `__attribute__=3`, and because the corpus already compiles
clean with GCC, harness buildability should be **far more achievable here than on SAS_ECU**. This is
the highest-value next measurement and it is **not yet evidence**.

---

## 7. Summary of Phase 2 + Phase 3 conclusions

**[MEASURED] Facts**
1. Corpus is **known-good**: 9/9 TUs compile clean under GCC 16.1.0.
2. Engine analysed **9/9 TUs, 195 functions, 0 failures**, under the `standard-c` profile.
3. Test generation is **healthy** (2–10 per function typical).
4. **Two compiler-independent defects found** (§5.1 zero-test, §5.2 volatile/oracle).
5. FreeRTOS is **preprocessor-heavy** (1410 defines / 1503 conditionals) and **extension-light**
   (`__asm=0`).

**[OPINION] Judgements**
1. **The architecture is holding up well.** The frontend consumed an industrial GCC codebase under a
   non-GCC profile with zero failures. The prompt asked whether the architecture is fundamentally
   correct; the first evidence says **largely yes**, at least through M6.
2. **A GccProfile may be less urgent than assumed.** `standard-c` already parses everything. The
   pressure will come at *layout/ABI* and *harness build*, not at parse. **[HYPOTHESIS]** — Phase 4
   should test it rather than assume it.
3. **The two defects found are worth more than the metrics.** Both are architecture-level, both are
   compiler-independent, and **both were invisible on SAS_ECU** — they were masked by worse problems.
   This validates the decision to add a second corpus.

**Open question for Phase 4. [HYPOTHESIS]** "0 failures" is measured as *absence of reported errors*,
not as *resolution completeness*. Given M5's known ~75% member/call resolution on SAS_ECU and its
silence when it fails, the FreeRTOS 0 may be hiding the same gap. **Get the metric before trusting
the row.**
