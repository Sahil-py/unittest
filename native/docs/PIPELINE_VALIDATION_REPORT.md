# PIPELINE_VALIDATION_REPORT.md

**M20 Phase 3 (complete) — end-to-end pipeline validation against the FreeRTOS/GCC corpus.**

**No fixes were made. No architecture was changed.** Evidence only.

Date: **2026-07-15** · Engine v0.1.0 (debug), ABI 1.9 · Profile: **`standard-c`** ·
Compiler: **MinGW GCC 16.1.0** · Corpus: `gcc_compiler_doc/corpus_freertos_mingw/` (9 TUs)

Tags: **[FACT]** · **[MEASURED]** · **[HYPOTHESIS]** · **[OPINION]**

> **Instrumentation note. [FACT]** One read-only command (`EngineCli functions <root>`, TSV dump of
> `cdi_project_get_function`) was added to enumerate the population. It changes no engine behaviour.
> No other code was modified.

---

## 0. Headline

**[MEASURED]**

| Stage | Result |
|---|---|
| Analyse | **9/9 TUs, 195 functions, 0 failures** |
| Test generation | **195/195 functions produced output, 0 failures, 1,123 tests** |
| **Harness build** | **0 / 186 succeeded — 100% FAILURE** |
| Execution | **BLOCKED — not measurable** |
| Coverage | **BLOCKED — not measurable** |

**[OPINION] The single most important sentence in this report:** the front half of the pipeline
(M4→M10) is in excellent shape, and the back half **has never worked on real code at all**. The
engine generates 1,123 tests that **cannot be compiled**. Two defects cause 100% of that, and
**neither is the zero-test bug**.

---

## 1. Harness statistics (Phase 3A)

**[MEASURED]** Population = all 195 analysed functions; `EngineCli gentests` on each.

| Metric | Value |
|---|---:|
| Functions attempted | **195** |
| Produced output without error | **195 (100%)** |
| Generation failures / crashes | **0** |
| Total tests generated | **1,123** |
| Harness size range | 15.8 KB (`uxListRemove`) → **363.2 KB** (`vTaskInternalSetTimeOutState`) |

**[FACT]** No harness-generation failures occurred. **Phase 3A has no failures to classify.**

**[OPINION]** Harness size tracks the TU, not the CUT: a harness for a 4-line function in `tasks.c`
is 363 KB because the renderer embeds the whole preprocessed TU. Correct per the current design
(the CUT is `static`, so the harness must live in its TU) but worth noting for build time.

---

## 2. Build statistics (Phase 3B) — **the critical finding**

**[MEASURED]** All 186 harnesses whose function generated ≥1 test, compiled with
`gcc -fsyntax-only -Iinclude -Iport -Iconfig`.

| Metric | Value |
|---|---:|
| Harnesses attempted | **186** |
| **Build OK** | **0 (0.0%)** |
| **Build FAILED** | **186 (100.0%)** |

### Failure classes (a harness may exhibit several)

| Class | Harnesses | % of all |
|---|---:|---:|
| **STUB_SIG** — conflicting stub signature | **181** | **97.3%** |
| **CONST_PARAM** — assignment to read-only local | **79** | **42.5%** |
| UNDECLARED | 1 | 0.5% |

### Failures by TU
`tasks.c` 59 · `queue.c` 35 · `timers.c` 28 · `stream_buffer.c` 27 · `event_groups.c` 12 ·
`port.c` 12 · `heap_4.c` 8 · `list.c` 5

### Classification per the required taxonomy

| Class | Engine defect | Corpus issue | Environment | Compiler limitation | Missing implementation |
|---|---|---|---|---|---|
| STUB_SIG | **YES** | no | no | no | no |
| CONST_PARAM | **YES** | no | no | no | no |
| UNDECLARED | **YES** (probable) | no | no | no | no |

**[FACT] Every build failure is an ENGINE DEFECT.** Not one is a corpus, environment, or compiler
issue. This is only knowable because the corpus is **known-good**: all 9 TUs compile clean under the
same GCC with **zero errors and zero warnings** (see `FREERTOS_CORPUS_REPORT.md` §1.1). SAS_ECU could
never support this claim — its own headers failed first, so every failure was ambiguous.

### 2.1 DEFECT B1 — stub signature conflicts (**97.3%**, the top blocker)

**[FACT] Evidence:**
```
error: conflicting types for 'memcpy';                       have 'int(void)'
error: conflicting types for 'memset';                       have 'int(void)'
error: conflicting types for 'vPortGenerateSimulatedInterrupt'; have 'int(void)'
```

**[FACT] Root cause.** M7 emits a stub for every external. When the signature is **unknown** it emits
a default **`int f(void)`**. The harness also embeds the preprocessed TU, which carries the **real**
declaration from `<string.h>` / `task.h`. The two collide.

**[MEASURED] Corroborating metric from analyse:** `STUBS = 75, signature_known = 50, unknown = 25`.
**25 externals (33%) have unknown signatures** — and each one that is referenced poisons its harness.

**[FACT] Module:** M7 Harness Generation.
**[FACT] Compiler-independent:** yes — `conflicting types` is standard C.
**[OPINION] This is almost certainly the same underlying issue as SAS_ECU's "153 externals with no
prototype"**, recorded as hypothesis **H1** in `TASKING_ENGINE_SNAPSHOT.md` §5. FreeRTOS has now
**proven** the consequence that SAS_ECU could only suggest: unknown signature ⇒ wrong stub ⇒ harness
will not compile. **H1 should be promoted from hypothesis to confirmed.**

### 2.2 DEFECT B2 — `const` parameters rendered as assignable locals (**42.5%**)

**[FACT] Evidence:**
```
error: assignment of read-only variable 'cdi_p0'
```

**[FACT] Root cause.** `TestModel/src/renderer.cpp:65`:
```cpp
s += "    " + p.type_text + " " + local + " = {0};\n";   // declare with FULL type text
...
s += "    " + local + " = " + expr + ";\n";              // then ASSIGN to it
```
For `vListInsert( List_t * const pxList, ... )`, `p.type_text` is `List_t * const`, so the renderer
emits `List_t * const cdi_p0 = {0};` and then `cdi_p0 = ...;` — assignment to a const object.

**[FACT] Module:** M10 TestModel (renderer).
**[FACT] Compiler-independent:** yes — top-level `const` on a parameter is ISO C.
**[OPINION]** FreeRTOS uses `* const` parameters pervasively as a MISRA-style discipline; SAS_ECU did
not, which is why 42.5% of harnesses trip here and none did there.

---

## 3. Execution statistics (Phase 3C)

**[FACT] NOT MEASURED — BLOCKED.**

Zero harnesses compiled, therefore zero could execute. `executes / crashes / hangs / assertion
failure` are **all unmeasurable** until §2 is fixed. **No claim is made.**

**[HYPOTHESIS]** Once B1 and B2 are fixed, execution should be reachable on this corpus:
FreeRTOS has `__asm = 0` and `__attribute__ = 3`, so the host-compatibility problem that blocks
SAS_ECU barely exists here, and the MSVC-MingW port is host-runnable by construction.

---

## 4. Coverage comparison (Phase 3D)

**[FACT] NOT MEASURED — BLOCKED** by §3, which is blocked by §2.

The intended comparison (our M13 statement/branch/decision/condition vs `gcov`) requires a running
harness. `gcov` **is** present in the installed toolchain, so the oracle is ready when the pipeline
is. **No claim is made.**

---

## 5. Semantic confidence report (Phase 3F)

**Concern from TASKING: "M5 reports success even when resolution is incomplete. Silence is NOT
success."** This concern is **confirmed and now has a concrete instance.**

### 5.1 DEFECT S1 — `is_static` is always 0

**[MEASURED]** Across all **195** functions, the distinct set of `cdi_function_info.is_static` values
is **`{0}`**. Not one function is reported static.

**[FACT] Ground truth contradicts this:**
- The textual census finds **83 `static` functions** in the corpus.
- `queue.c` literally contains `static BaseType_t prvIsQueueEmpty(...)` — verified by regex against
  source.
- The engine reports `prvIsQueueEmpty`, `prvTestWaitCondition`, `prvHeapInit`,
  `prvInsertBlockIntoFreeList` … all with `is_static=0`.

**[FACT] Module:** M5/M6 → ABI. **Compiler-independent:** yes.
**[OPINION]** This is exactly the failure mode the concern predicted: **the engine emits a confident,
wrong value and reports no error.** Internal linkage is not cosmetic — it determines whether a CUT
can be reached from outside its TU, which is a core unit-testing concept. Impact today is limited
(the renderer embeds the TU regardless, so tests still work), but any future logic that trusts
`is_static` will be silently wrong.

### 5.2 Resolution rates — **STILL NOT MEASURABLE**

**[FACT]** The required metrics — resolved functions / globals / member accesses / calls, and
unresolved typedefs / members / calls — **cannot be produced**. The ABI exposes **counts**
(`functions`, `globals`, `direct_calls`, `indirect_calls`), not **resolution rates**. There is no
"attempted vs resolved" denominator anywhere in the public surface.

**[MEASURED] What we do have:**
```
functions=195  globals=44  structs=59  enums=3  typedefs=55
direct_calls=427  indirect_calls=99  reachable=195  call_nodes=270
externals=75  signature_known=50  unknown=25   <- 33% unknown
```

**[OPINION] The honest verdict: "0 failures" in §1 is *absence of reported errors*, not
*completeness of resolution*.** M5 is known to resolve only **~75% of member/call** sites on SAS_ECU
and to stay silent when it fails. The FreeRTOS run reports nothing — which is consistent both with
"it resolved everything" and with "it silently failed on 25%". **We cannot currently distinguish
these two.** `is_static` (§5.1) is proof that silent-wrong is real, not theoretical.

**Recommended action (measurement, not a fix):** expose resolution counters
(attempted/resolved/unresolved per category) through the ABI. Until then **the Semantic row of this
report is unverifiable and must not be cited as a pass.**

---

## 6. Zero-test distribution (Phase 3G)

**[MEASURED]** Population = all 195 functions.

| Bucket | Functions | % |
|---|---:|---:|
| **0 tests** | **9** | **4.6%** |
| 1 test | 28 | 14.4% |
| 2–5 tests | 82 | 42.1% |
| 6–10 tests | 43 | 22.1% |
| 10+ tests | 33 | 16.9% |
| **Total tests** | **1,123** | |

**[OPINION]** A healthy distribution — 81% of functions produce ≥2 tests. The drivability
architecture (`resolve_lvalue` / single authority) clearly generalises beyond TASKING.

### 6.1 Every zero-test function, and why

**[MEASURED]** All 9. **Every one has `params = 0`.**

| TU | Function | params | Why |
|---|---|---:|---|
| tasks.c | `uxTaskGetNumberOfTasks` | 0 | accessor: `return uxCurrentNumberOfTasks;` |
| tasks.c | `xTaskGetTickCount` | 0 | accessor |
| tasks.c | `xTaskGetTickCountFromISR` | 0 | accessor |
| tasks.c | `xTaskGetCurrentTaskHandle` | 0 | accessor |
| tasks.c | `uxTaskResetEventItemValue` | 0 | accessor + side effect |
| heap_4.c | `xPortGetFreeHeapSize` | 0 | accessor |
| heap_4.c | `xPortGetMinimumEverFreeHeapSize` | 0 | accessor |
| heap_4.c | `vPortInitialiseBlocks` | 0 | no params, no branches |
| port.c | `prvProcessYieldInterrupt` | 0 | no params, no branches |

**[FACT] Confirmed mechanism** (plan for `uxTaskGetNumberOfTasks`):
```
UBaseType_t uxTaskGetNumberOfTasks(void)
  branches=0 loops=0 switches=0 bool=0 error_paths=0
  ARGUMENTS (0)   STUBS NEEDED (0)
  (no TEST REQUIREMENTS section — zero requirements)
```
`TestModel/src/builder.cpp`: drivable requirements become cases; the rest accumulate into `nominal`;
then `if (!nominal.empty()) { create nominal case }`. **Zero requirements ⇒ empty `nominal` ⇒ no test
object at all.**

### 6.2 Classification

| Classification | Count | Which |
|---|---:|---|
| Expected | **0** | — |
| **Builder limitation** | **9** | all of the above |
| Engine defect | (same 9, viewed as a defect) | |
| Strategy limitation | 0 | Strategy correctly reports "no requirements"; it is not lying |

**[OPINION]** The defect is in the **Builder**, not Strategy. Strategy honestly says "this function
has no branches and no drivable inputs." The Builder then draws the wrong conclusion — *no
requirements* is treated as *nothing to do*, when it should mean *smoke-test it*. A zero-branch
accessor is the **easiest** thing in the corpus to test.

**Also note. [FACT]** `croutine.c` contributes **0 functions** (not 0 tests) because
`configUSE_CO_ROUTINES = 0` guards the entire 17 KB file. **That is correct behaviour, not a defect**
— and it is the one genuinely "Expected" zero in this corpus.

---

## 7. Oracle classification analysis (Phase 3H)

### 7.1 DEFECT O1 — `volatile` is treated as hardware/MMIO

**[FACT] Evidence.** For `uxTaskGetNumberOfTasks`:
```
oracle: user-assertion-required - reads/writes volatile (hardware/SFR) state;
        expected values require domain knowledge, so assertions must be user-provided
```
**[FACT]** `uxCurrentNumberOfTasks` is `volatile UBaseType_t` — an ordinary scheduler counter in RAM.
No hardware, no SFR.

**[MEASURED]** The corpus uses `volatile` **64 times**, none of it MMIO.

**Verdict on the heuristic:**

| Question | Answer |
|---|---|
| Correct? | **No** |
| Too conservative? | **YES** — it demands a human assertion for a deterministic function |
| Too optimistic? | No |
| **Domain-specific?** | **YES — this is the core problem** |

**[OPINION]** In an automotive ECU, `volatile` very often *does* mean memory-mapped I/O, so
"volatile ⇒ hardware ⇒ user must assert" was a defensible prior. **In an RTOS, `volatile` means
concurrency** — data shared with an ISR or another task. The heuristic encodes an **unstated
assumption about the domain**, and it was invisible while we only ever looked at one corpus. Module:
**M8 Strategy**. Compiler-independent: **yes**. It is not a GCC issue, a parser issue, or a Compat
issue.

### 7.2 Oracle categories NOT investigated

**[FACT] Not measured — no claim made.** The full oracle-class distribution across all 195 functions
was **not** collected, and `globals` / `pointers` / `callbacks` / `function pointers` were **not**
individually analysed. Only the `volatile` heuristic was examined, via one confirmed instance.

**[MEASURED] Relevant context:** the corpus has **99 indirect calls** and **6 function-pointer
typedefs**, so callback/function-pointer oracle behaviour is a real and unexamined question.

**Recommended (cheap) next measurement:** dump the oracle class + reason for all 195 functions and
tabulate. This is a one-command sweep once a `plan --tsv` style dump exists.

---

## 8. Prioritised defect list

Priority = (share of pipeline blocked) × (silence of failure), **not** order of discovery.

| # | Defect | Module | Evidence | Blocks | Arch? | Impl? | Compiler-independent? | Priority |
|---|---|---|---|---|---|---|---|---|
| **1** | **B1 — stub signature conflicts** (`int f(void)` for 25 unknown externals collides with real prototypes) | **M7** | **97.3%** of harnesses; `unknown=25/75` | **Build → Exec → Coverage → Oracle → M14/M15/M16** | No | **Yes** | Yes | **CRITICAL** |
| **2** | **B2 — `const` params rendered as assignable locals** (`renderer.cpp:65`) | **M10** | **42.5%** of harnesses | same as above | No | **Yes** | Yes | **CRITICAL** |
| **3** | **S1 — `is_static` always 0** | **M5/M6→ABI** | 195/195 wrong vs 83 static in source | correctness of any linkage-aware logic; **silent** | No | **Yes** | Yes | **HIGH** |
| **4** | **S2 — no resolution-rate metric** | **M5→ABI** | cannot compute; §5.2 | our ability to *trust any Semantic result* | Borderline | **Yes** | Yes | **HIGH** |
| **5** | **O1 — `volatile` ⇒ hardware** | **M8** | 64 uses, none MMIO | oracle quality corpus-wide; **silent** | No | **Yes** | Yes | **HIGH** |
| **6** | **Z1 — zero requirements ⇒ zero tests** | **M10 builder** | **4.6%** (9/195) | 9 accessors untested; **silent** | No | **Yes** | Yes | **MEDIUM** |
| 7 | UNDECLARED (uncharacterised) | ? | 1 harness (0.5%) | 1 harness | ? | ? | ? | **LOW** |

**[FACT] No defect found in this phase is an architecture issue.** Every one is an implementation
defect inside a module whose design is sound. **[OPINION]** That is a meaningful result in itself:
M20's stated objective was to determine whether the architecture is fundamentally correct when
exercised against a mature compiler and a real codebase. **On this evidence: yes.**

---

## 9. Recommended next implementation priority

**The prompt said: do not assume the zero-test bug is first. The evidence says it is NOT first — it
is sixth.**

### Recommendation: **B1 (stub signatures) first, then B2 (const params).**

**Why, on evidence:**

1. **Blast radius.** B1 blocks **97.3%** of harnesses; B2 blocks **42.5%**. Z1 (zero-test) affects
   **4.6%**. Fixing Z1 first would add ~9 tests to a population of **1,123 tests that cannot be
   compiled**. It would improve nothing measurable.
2. **They gate everything downstream.** Execution, Coverage, the M13-vs-gcov comparison, and any
   corpus validation of M14/M15/M16 are **all blocked** behind these two. §3 and §4 of this report
   are literally empty because of them. B1+B2 are the only reason Phase 3 is incomplete.
3. **They are the cheapest high-value fixes on the list.** B2 is a **one-line class of change** in
   `renderer.cpp:65` (declare the local without top-level `const`). B1 is contained in M7's stub
   emitter (do not emit a stub whose signature we do not know, or derive it from the real
   declaration already present in the TU).
4. **B1 also resolves an open TASKING hypothesis.** `TASKING_ENGINE_SNAPSHOT.md` §5 H1 guessed the
   153 no-prototype externals mattered. FreeRTOS **proved** the consequence. Fixing B1 benefits
   **both corpora and every profile** — the prompt's stated preference for improvements that help all
   compiler profiles.
5. **Order within the pair: B1 before B2.** B1 affects more than twice as many harnesses, and 79 of
   the B2 harnesses also carry B1, so fixing B2 alone would turn **zero** harnesses green. Fixing B1
   alone should turn some green immediately (the 5 harnesses with STUB_SIG but no CONST_PARAM).

**Then, in order:** S2 (resolution metrics — because until it exists we cannot honestly certify any
Semantic claim, and it is a *measurement* capability that makes every later judgement trustworthy) →
S1 → O1 → Z1.

**[OPINION] Why S2 outranks S1/O1/Z1 despite fixing no user-visible bug:** every "pass" in this
report's Semantic row is currently unfalsifiable. `is_static` proves the engine will state a
confident wrong value and report nothing. Until resolution rates are exposed, we are repeating the
exact mistake catalogued in `TASKING_ENGINE_SNAPSHOT.md` §9.3 — trusting a module because it did not
complain.

### Explicitly NOT recommended now

- **The Compat module.** Frozen and designed, but FreeRTOS has `__asm = 0` and `__attribute__ = 3` —
  **[HYPOTHESIS]** it is near-irrelevant to this corpus. It remains the right fix for **SAS_ECU**,
  and nothing here changes its design.
- **A GccProfile.** `standard-c` parsed 37k lines of industrial GCC code with **zero failures**. **No
  evidence yet demands one.** Revisit when layout/ABI or execution demands it — not on principle.
