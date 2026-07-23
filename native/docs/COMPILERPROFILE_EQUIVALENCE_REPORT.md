# COMPILERPROFILE_EQUIVALENCE_REPORT.md

**M20 — does our preprocessor observe the same translation unit that GCC does?**

**No fixes were made.**

Date: **2026-07-15** · Engine v0.1.0, ABI 1.9 · Profile `standard-c` ·
Reference: MinGW GCC 16.1.0 · Corpus: `corpus_freertos_mingw`

Tags: **[FACT]** · **[MEASURED]** · **[HYPOTHESIS]** · **[OPINION]**

---

## 0. VERDICT

# ❌ NOT EQUIVALENT — M-1 MUST NOT PROCEED

**[MEASURED]** GCC predefines **422** macros. `standard-c` predefines **0**.

**[FACT]** `Profile/include/profile/compiler_profile.h:144`:
```cpp
[[nodiscard]] virtual const std::vector<MacroDef>& predefined_macros() const noexcept {
    static const std::vector<MacroDef> kNone;   // "default to none, so a minimal profile
    return kNone;                               //  (StandardCProfile) need not implement them"
}
```
**`standard_c_profile.cpp` never overrides it.** Not `__STDC__`, not `__STDC_VERSION__`, not
`__GNUC__`, not `__x86_64__`.

**[MEASURED]** The corpus branches on exactly the macros we lack:

| Macro | GCC value | In CompilerProfile? | Same value? | Corpus conditionals |
|---|---|---|---|---:|
| `__x86_64__` | defined (1) | **NO** | **NO** | **6** |
| `__GNUC__` | **16** | **NO** | **NO** | **5** |
| `__GNUC_MINOR__` | 1 | **NO** | **NO** | 0 |
| `__GNUC_PATCHLEVEL__` | 0 | **NO** | **NO** | 0 |
| `__STDC__` | 1 | **NO** | **NO** | 0 |
| `__STDC_VERSION__` | 202311L | **NO** | **NO** | 0 |
| `__STDC_HOSTED__` | 1 | **NO** | **NO** | 0 |

**[FACT] We take the wrong branch in 11 conditionals — and the consequences are not cosmetic.**

---

## 1. Impact — which declarations become different

### 1.1 🔴 **`BaseType_t` — FreeRTOS's most fundamental type — has the WRONG WIDTH**

**[FACT]** `portmacro.h:50`:
```c
#if defined( __x86_64__ ) || defined( _M_X64 )
    #define portBASE_TYPE    long long
    typedef long long            BaseType_t;
    typedef unsigned long long   UBaseType_t;
#else
    /* 32-bit branch: typedef long BaseType_t; */
#endif
```

| | GCC (real) | Our engine |
|---|---|---|
| `__x86_64__` | **defined** | **not defined** |
| Branch taken | **64-bit** | **32-bit** ❌ |
| `BaseType_t` | `long long` (**8 bytes**) | `long` (**4 bytes**) |
| `UBaseType_t` | `unsigned long long` | `unsigned long` |

**[OPINION] This is the most serious finding of M20 so far.** `BaseType_t` is the return type or a
parameter of a large fraction of the FreeRTOS API. **Every one of the 195 analysed functions that
touches `BaseType_t`/`UBaseType_t` was analysed with a type of the wrong width.** Our engine did not
analyse the program GCC compiles. It analysed **a different program**.

### 1.2 🔴 Struct layout diverges

**[FACT]** `portmacro.h:89`:
```c
#if defined( __x86_64__ ) || defined( _M_X64 )
    #define portBYTE_ALIGNMENT    8
#else
    #define portBYTE_ALIGNMENT    4
#endif
```
**[FACT]** GCC → **8**; ours → **4**. **[HYPOTHESIS]** Any layout M3 computes for an aligned FreeRTOS
structure is therefore wrong for this corpus. Not verified, but it follows directly.

### 1.3 🔴 We compile the **MSVC** variant of the port, not the GCC variant

**[FACT]** `portmacro.h:139`:
```c
#ifdef __GNUC__
    #define portGET_HIGHEST_PRIORITY( uxTopPriority, uxReadyPriorities )   \
        __asm volatile ( "bsr %1, %0\n\t" ... )          <- GCC branch: INLINE ASM
#else
    #pragma intrinsic(_BitScanReverse64)                 <- MSVC branch: WE TAKE THIS
    ...
#endif
```
and `portmacro.h:174`:
```c
#ifndef __GNUC__
    __pragma( warning( disable:4211 ) )   /* MSVC-only extension — WE PROCESS THIS */
#endif
```

**[FACT]** Because `__GNUC__` is undefined for us, we take the **MSVC** side everywhere: we consume
`#pragma intrinsic(_BitScanReverse64)` and `__pragma(warning(...))`, and we **never see the GCC
inline-asm** definition that the real build uses.

### 1.4 Other divergences

**[FACT]** `portmacro.h:75` — `portTICK_TYPE_IS_ATOMIC` is defined only on the 64-bit branch, so we
miss it → **[HYPOTHESIS]** different critical-section code is compiled in.
**[FACT]** `port.c:252`/`:260` — `#pragma GCC diagnostic push/pop` blocks are skipped by us (benign).
**[FACT]** `deprecated_definitions.h:230` — an `#ifdef __GNUC__` block we skip (benign here).

### 1.5 Which functions / types / call-graph edges disappear?

**[MEASURED] Honest answer: none measurably disappeared — and that is itself alarming.**
Our run reported **195 functions, 0 parse failures, 0 unresolved anything**. The divergence did
**not** manifest as missing functions or broken edges. It manifested as **the same functions with
silently wrong types**.

**[OPINION] This is the worst possible failure shape** and it is the exact pattern this project keeps
hitting (`TASKING_ENGINE_SNAPSHOT.md` §9.3): the pipeline reports total success while operating on
wrong data. A missing function would have been loud. A 4-byte `BaseType_t` where the compiler has 8
is silent, and every downstream number inherits it.

---

## 2. Does this invalidate Phase 3?

**[OPINION] Partially — and the affected rows must be re-run after the profile is fixed.**

| Phase 3 finding | Still valid? | Reasoning |
|---|---|---|
| Analyse: 9/9 TUs, 0 failures | **Valid but misleading** | true of *our* TU, which is not GCC's TU |
| 195 functions, 1,123 tests | **Counts valid, types suspect** | function set unaffected; `BaseType_t` widths wrong |
| **B2** — `const` params (`renderer.cpp:65`) | **VALID** | `List_t * const` is unaffected by these macros |
| **M-1** — `memcpy` (no `string.h`) | **VALID** | `<string.h>` is unconditional in all 4 TUs |
| **M-2** — `vPortGenerateSimulatedInterrupt` | **NOW SUSPECT** | its declaration is outside the `__GNUC__` block, **but** it is reached via `portYIELD()` from macro machinery that *is* branch-dependent. **[HYPOTHESIS]** the divergence may be the missing piece — this must be re-checked after the profile is fixed, **before** any M-2 implementation |
| S1 — `is_static` always 0 | **VALID** | unrelated to macros |
| O1 — `volatile` ⇒ hardware | **VALID** | unrelated |
| Z1 — zero-test | **VALID** | unrelated |
| Coverage / execution | not measured | — |

**[OPINION]** The build-failure classification (STUB_SIG 97.3% / CONST_PARAM 42.5%) is probably
**robust**, because neither failure class depends on these macros. But it was measured against a TU
GCC would not accept as identical, so it should be **re-measured** once the profile is corrected.

---

## 3. Recommendation

### **CompilerProfile MUST model GCC predefined macros BEFORE any further implementation.**

**[OPINION] Reasons, in order:**

1. **We are currently measuring the wrong artefact.** Every M20 number rests on "we analysed what GCC
   compiles." For this corpus that premise is **false**. Fixing M-1 first would be optimising a
   pipeline whose input is wrong.
2. **The mechanism already exists — this is not new architecture.** `CompilerProfile::predefined_macros()`
   is part of the frozen interface, `MacroDef` exists, `Preprocessor::seed_predefined()` exists, and
   the **TASKING profile already does this** (seeded from `predefined_macros.json` so that real
   TASKING headers guarded by `#ifdef __TASKING__` preprocess correctly). **`standard-c` is simply
   the profile that never implemented it** — the header comment says so explicitly. This is filling
   in a designed-for hole, not cutting a new one.
3. **It is the honest reading of "everything must flow through CompilerProfile."** Predefined macros
   are *definitionally* compiler-specific knowledge, and ADR-002 names `predefined_macros()` as part
   of "the single door for compiler-specific knowledge."
4. **It re-opens the GccProfile question — with evidence this time.** `FREERTOS_CORPUS_REPORT.md` §7
   said no evidence yet demanded a GccProfile because `standard-c` parsed everything. **That
   conclusion was wrong**, and this report supersedes it: `standard-c` parsed everything *by taking
   the non-GCC branch*. **[OPINION] A GccProfile (or a GCC-configured `standard-c`) is now
   evidence-backed, not speculative.**

**[OPINION] Design caution — do NOT hardcode 422 macros.**
- The corpus needs only **2** (`__GNUC__`, `__x86_64__`) to be correct here. Dumping GCC's entire
  `-dM -E` output into a header would be exactly the "hardcode GCC assumptions" the M20 principles
  forbid.
- **[HYPOTHESIS]** The right shape is: version macros (`__GNUC__` etc.) from the profile's identity,
  and **target/arch macros (`__x86_64__`) from the resolved ABI** — which already knows pointer size
  and endianness. That keeps it derived, not copied, and mirrors the `standard_headers.cpp` decision.
- **[FACT] `__x86_64__` is an ARCH macro, not a compiler macro.** It would be equally true for Clang
  or MSVC (`_M_X64`) on the same target. **[OPINION]** It belongs with target semantics (the ABI),
  not with the compiler's identity — worth deciding deliberately rather than lumping all 422 together.

### Revised order

1. **CompilerProfile predefined macros** (this report) — everything else measures the wrong program until then.
2. **Re-run the Phase 3 measurements** — confirm the 195/1,123/97.3%/42.5% numbers survive.
3. **Re-check M-2** — the divergence may explain it; do not implement against it before this.
4. **M-1** (`string.h` at M1) — root cause confirmed and unaffected by this report.
5. **B2** (`const` params) — root cause confirmed and unaffected.

---

## 4. Method note + a correction to my own earlier evidence

**[FACT] Method.** GCC's predefined set was obtained with `gcc -dM -E -x c -` (422 macros). Our
profile's set was read from source (`compiler_profile.h:144` default + no override in
`standard_c_profile.cpp`) rather than by dumping our preprocessor, because **EngineCli has no
preprocess-dump command**. A token-level `gcc -E` vs our-output diff was therefore **not** performed.
**[OPINION]** The source evidence is conclusive for the *cause* (zero macros vs 422), but a real
`-E` diff would quantify the *full* blast radius and should be done when a dump command exists. **I
am not claiming to have diffed the two token streams.**

**[FACT] CORRECTION to `FREERTOS_CORPUS_REPORT.md` §3.** That report recorded **`asm / __asm = 0`**
for this corpus. **That is WRONG.** `portmacro.h:139` plainly contains
`__asm volatile ( "bsr %1, %0\n\t" ... )`. My census regex was `\b__?asm__?\b`, which requires a
**trailing** underscore and therefore matches `__asm__` but **never `__asm`**. The count should not
be 0.

**[OPINION]** This is the **fourth** false negative produced by my own tooling in this project —
after the Allman-brace grep that "found" 6 enums (真 424), the `": error"` filter that hid `LNK1168`,
and the `[regex]::Escape` + `-SimpleMatch` probe that "proved" the csproj referenced nothing. **The
pattern is now unmistakable: every wrong conclusion in this project has come from a search that
silently failed to match, not from bad reasoning about the code.** The `__asm = 0` figure also fed
the conclusion that "Compat is largely irrelevant to FreeRTOS" — **[HYPOTHESIS]** that conclusion may
still hold (the GCC-branch asm is one macro, and we never even take that branch), but it is now
**unverified and must be re-measured**, not cited.
