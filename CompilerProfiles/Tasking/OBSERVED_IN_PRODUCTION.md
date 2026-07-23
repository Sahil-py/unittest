# Observed in Production — SAS_ECU validation corpus

**Corpus:** `SAS_ECU-PV1_BOARDV6_V61_WithSecurity` — a real Infineon AURIX **TC33A** Steering
(Angle Sensor) ECU built with the TASKING VX-toolset. ~61.6 kLOC (154 `.c`, 286 `.h`) across
`Application / Driver (iLLD) / HAL / RTOS / Service / startup / Util`.

**Status of this document:** validation evidence, not specification. The corpus is
*representative input*. Per project directive, findings here are classified by **origin** so
that non-TASKING constructs (Infineon iLLD wrappers, other-compiler spellings, generated code)
do **not** leak into the TASKING compiler profile or the parser.

---

## 1. What the corpus CONFIRMED (TASKING profile is correct)

The production TASKING build path exercises exactly the compiler-level constructs the profile
already models. All resolve via `TASKINGProfile` (pinned by
`test_tasking_production_corpus_findings`):

- **Compiler intrinsics:** `__mtcr __mfcr __dsync __isync __ldmst __nop __min __max __minu
  __maxu __extr __extru __insert __mulfractlong __round16 __cmpswapw __disable_and_save
  __restore __sat` — all present in `intrinsic_functions.json` / the profile table.
- **Inline asm:** `__asm(...)` with GCC-style constraint operands (`"d"`, `"a"`, `"=d"` …),
  used heavily in the iLLD TASKING intrinsics header. Profile: `KeywordKind::InlineAsm`.
- **Packed DSP types:** `__packb` (194×), `__packhw` (112×). Profile: extension types with the
  documented non-natural alignments.
- **Memory qualifier:** `__far` (23×). Profile: `StorageQualifier`.
- **Predefined macro:** `__TASKING__` is the iLLD compiler-selection gate (see §4). Seeded by
  `predefined_macros()`.
- **Attributes:** `packed`, `weak`, `section` (all present; `packed` layout-affecting).
- **Pragmas:** `optimize/endoptimize`, `section`, `tradeoff`, `weak`, `clear/noclear`,
  `warning`, `runtime`, `nomisrac`, `immediate_in_code`, `extern` — all present.

## 2. New TASKING feature discovered → implemented + regression-tested

- **Attribute `__name__` shorthand.** Production uses `__noreturn__` (14×), `__noinline__`
  (14×), `__jump__` (14×) — the underscore-wrapped shorthand documented in `attributes.json`
  ("for names not already starting with underscore"). `TASKINGProfile::find_attribute` now
  strips a matching `__…__` wrapper and retries, so `__noreturn__` resolves to `noreturn`.
  **Origin: TASKING (documented).** Feature added; regression test added.

## 3. Observed but DELIBERATELY EXCLUDED — origin ≠ TASKING compiler

These appear in the corpus but must **not** become TASKING profile features. Excluded, and the
exclusion is pinned by tests (so a later careless addition fails CI).

| Token(s) | Count | Origin | Why excluded |
|---|---|---|---|
| `__attribute__((intrinsic_function))`, `((intrinsic_pseudo))` | 22 / 11 | **Infineon iLLD — DCC variant** (`IfxCpu_IntrinsicsDcc.h` only) | Diab/DCC attribute spelling; not accepted by `ctc`. Inactive in a TASKING build. |
| `#pragma GCC …` | 4 | **iLLD GNUC / GCC-compat** | GCC pragma; not a TASKING pragma. |
| `__upackb`, `__upackhw` (types) | 97 / 63 | **Infineon iLLD — DCC/GHS/GNUC variants** | Unsigned-packed *type aliases*. TASKING spells it `unsigned __packb`. |
| `__adds __addsu __subs __subsu __roundf __absf __geqf __leqf __neqf __sqrtf __setareg __nops __mtcr_no_isync __popcnt` … | many | **Infineon iLLD friendly-name layer** | `#define __adds Ifx__adds` etc. — wrappers over `__asm`/real intrinsics, defined *in the iLLD TASKING header*, not compiler builtins. |
| `Ifx__*`, `__jumpToFunction`, `__moveToDataParam0`, `__cmpAndSwap`, `__setStackPointer`, `__checkrange`, `*_stdreal`, `*X` | many | **Infineon iLLD inline wrappers** | camelCase / suffixed helper functions defined in headers. |
| `__asm__` | 243 | **GNU spelling** | Only in the DCC/GHS/GNUC variant headers; the TASKING variant uses `__asm`. |
| `__GNUC__ __clang__ __DCC__ __ghs__ __IBMC__ __WATCOMC__ __HIGHTEC__ __ARMCC_VERSION` | many | **Other compilers' predefined macros** | Portability-header compiler detection. Not TASKING. |

### `#pragma … save/restore` argument pattern
`#pragma optimize restore`, `#pragma section code restore`, `#pragma section farrom restore`,
and a bare `#pragma restore` appear. `restore`/`save` are **arguments** to `optimize` / `section`
(a save/restore stack), not standalone pragmas. Profile keeps `optimize` / `section` as the
pragma names; the parser treats the trailing token as an argument. **Origin: TASKING.**

## 4. Why the predefined-macro seed is load-bearing (validated)

iLLD selects its per-compiler intrinsic implementation with:

```c
#if defined(__DCC__)
  #include "IfxCpu_IntrinsicsDcc.h"
#elif defined(__TASKING__)
  #include "IfxCpu_IntrinsicsTasking.h"
#elif defined(__ghs__)
  ...
```

A parser configured with the TASKING profile **must** seed `__TASKING__` (which
`predefined_macros()` does) so the preprocessor selects the TASKING branch. This is precisely
what keeps the DCC `intrinsic_function` attributes and `__upackb` types (§3) out of the active
translation unit — the exclusion is structural, driven by the seed, not by parser special-casing.

## 5. Open items for continued corpus-driven validation

- Full end-to-end preprocess+parse of the SAS_ECU TASKING build path (M3 parser-integration
  milestone) — use this corpus as a standing regression suite, not a one-off.
- Enumerate every `#pragma`/attribute/intrinsic reached **after** preprocessing with the
  `__TASKING__`-seeded macro set (i.e. the constructs actually live in a TASKING build), and
  reconcile any remainder against the manuals.
