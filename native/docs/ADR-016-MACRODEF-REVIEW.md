# ADR-016 — `MacroDef` Minimality Review

**Verdict: (2) — `MacroDef` needs ONE additional field. But NOT the one I predicted.**
**ADR not modified. Nothing implemented.**

Date: 2026-07-15

---

## 0. Headline: my `__STDC_NO_ATOMICS__` hypothesis was WRONG about the model

**[FACT]** `MacroDef{name, value}` **can** represent all three definedness states:

| State | Representation | Works? |
|---|---|---|
| not defined | **absent from the vector** | ✅ |
| `#define X` | `{name, value=""}` | ✅ |
| `#define X 0` | `{name, value="0"}` | ✅ |

**Set membership already encodes definedness.** No `is_defined` field is needed. My previous review
claimed *"`MacroDef{name,value}` cannot distinguish these three"* — **that was wrong.** It confused a
**data defect** with a **model defect**.

**[FACT] But the investigation found a real model defect anyway:** `MacroDef` **cannot represent
function-like macros**, and **both** compilers we support need them.

---

## Q1 — Semantics of the five states

**[FACT]** All five are genuinely different **compiler facts** — each produces different observable
preprocessing:

| State | `#ifdef X` | `#if X` | Different fact? |
|---|---|---|---|
| not defined | **false** | `0` (identifier → 0) | ✅ |
| `#define X` | **true** | ⚠️ **ERROR** — empty controlling expression | ✅ |
| `#define X 0` | **true** | **false** | ✅ |
| `#define X 1` | **true** | **true** | ✅ |
| `#define X expr` | true | value of expr | ✅ |

**Not merely textual renderings.** `not defined` vs `#define X 0` invert `#ifdef`; `#define X` vs
`#define X 0` differ under `#if`. These are behavioural facts, not formatting.

**[FACT] GCC empirically confirms the ISO semantics:**
```
__STDC_NO_ATOMICS__   ABSENT   (GCC supports atomics -> macro NOT emitted)
__STDC_NO_THREADS__   ABSENT
__STDC_NO_VLA__       ABSENT
__STDC_HOSTED__       1        (defined, with value)
```
**Absence is the signal.** That is exactly how ISO C specifies the `__STDC_NO_*` family.

---

## Q2 — Is definedness fundamentally part of the macro model?

**No. Keep `MacroDef` unchanged for this purpose.**

**[OPINION]** Definedness is a property of the **set**, not of the **element**. A macro that is not
defined is not a `MacroDef` with a flag — **it is not a member**. Adding `is_defined` would create
two ways to say "undefined" (absent, or present-with-flag-false) — and **two representations of one
fact is exactly the C1 error** this review series already rejected.

**[FACT] The container is `std::vector<MacroDef>`; `{name, ""}` is distinguishable from absence.**
All three states are reachable today.

**One implementation caveat (not a model change). [HYPOTHESIS]** `seed_predefined()` must define
`{name, ""}` as *defined-with-empty-replacement*, not skip it. Unverified — worth a test, not a
redesign.

---

## Q3 — Three representations

| | **A) `{name, value}`** (today) | **B) `{name, is_defined, value}`** | **C) `{name, params[], value}`** |
|---|---|---|---|
| not defined | ✅ absent | ⚠️ **two ways** — absent *or* flag=false | ✅ absent |
| `#define X` | ✅ `value=""` | ✅ | ✅ |
| `#define X 0` | ✅ | ✅ | ✅ |
| **function-like** | ❌ **CANNOT** | ❌ **CANNOT** | ✅ `params={"c"}` |
| **GCC** (11 fn-like) | ❌ | ❌ | ✅ |
| **TASKING** (`__SFRFILE__(cpu)`) | ❌ | ❌ | ✅ |
| Clang / MSVC | ❌ (same fn-like family) | ❌ | ✅ |
| Minimality | smallest, **insufficient** | **+1 redundant field, still insufficient** | **+1 field, sufficient** |
| Correctness | ❌ | ❌ | ✅ |

**[OPINION] B is strictly worse than A** — it adds a field that duplicates set membership *and* still
fails the real requirement. **The obvious-looking fix is the wrong one.**

**Smallest sufficient representation: C** — `params` empty ⇒ object-like.

---

## Q4 — TASKING KB: how many macros rely on definedness?

**[FACT] The KB already knows this matters.** Its own header note:

> *"Values marked 'expandsWhenTrue' are only defined under a condition; when the condition is false
> the identifier is **NOT a defined macro** (so `#ifdef` is false)."*

**[FACT] And it encodes definedness as PROSE in the value field** — 29 documented macros:

| Macro | KB `value` | Problem |
|---|---|---|
| `__CORE_TC18__` | **`"defined (no value / 1)"`** | prose, not a value |
| `__CPU_TC49X__` | **`"defined"`** | prose |
| `__EXCEPTIONS` | **`"defined"`** | prose |
| `__PIC__` | `"12"` — *"Otherwise **not a macro**"* | conditional definedness |
| `__PRECISE_LIB_FP__` | `"1"` — *"Otherwise **not defined**"* | conditional definedness |
| `__CPU__` | *"**Not defined** if --cpu not supplied"* | conditional definedness |
| `__STDC__` | `"1 or 0"` | conditional value |
| `__STDC_VERSION__` | `"201710L \| 201112L \| 199901L \| 199409L"` | depends on `--iso` |
| `__MISRAC_VERSION__` | `"1998 \| 2004 \| 2012"` | depends on caps |
| `__PROF_ENABLE__` | `"0 or 1"` | depends on caps |
| **`__SFRFILE__(cpu)`** | **`"functionLike": true`** + `usedForParser: true` | 🔴 **see Q4.2** |

**[MEASURED] ~8 of 29 documented macros are definedness-dependent; ~5 are caps-conditional; 1 is
function-like.**

**[MEASURED] Impact on the ACTIVE seed (`tasking_macros.inc`, 11 entries): LOW.** Only
`__STDC_NO_ATOMICS__` is suspect (Q4.1). The rest of the definedness-dependent macros
(`__CPU_TC49X__`, `__PIC__`, `__PRECISE_LIB_FP__`, `__SFRFILE__`) are **not currently seeded** — they
are **latent**, waiting for a project that sets `--cpu`.

### Q4.1 — `__STDC_NO_ATOMICS__`: the KB is internally contradictory

**[FACT]** The KB entry:
```json
{"name": "__STDC_NO_ATOMICS__", "value": "0",
 "meaning": "(C11/C17) Expands to 0: atomic types and <stdatomic.h> ARE supported.",
 "example": "#if !defined(__STDC_NO_ATOMICS__)"}
```

**[FACT] The `meaning` and the `example` contradict each other.** If the macro is defined (to `0`),
then `!defined(__STDC_NO_ATOMICS__)` is **false** — so the example concludes *"atomics NOT
supported"*, the exact opposite of the stated meaning.

**[HYPOTHESIS] Two possible explanations, and I cannot choose between them:**
1. TASKING genuinely defines it to `0` — a **vendor quirk** that breaks the ISO idiom.
2. Our KB extraction turned *"not defined"* into *"defined to 0"* — **our defect**.

**[FACT] Unverifiable: `ctc` is licence-gated and must never be faked.**

**[OPINION] This is a DATA problem, not a MODEL problem.** `MacroDef{name,value}` can express the
correct answer under **either** explanation (`{name,"0"}` or absent). **The model is not the
constraint — the knowledge is.** Confidence should be `Documented`, never `Verified`, until a
licensed `ctc` arbitrates.

### Q4.2 🔴 — `__SFRFILE__(cpu)` is function-like AND `usedForParser: true`

**[FACT]**
```json
{"name": "__SFRFILE__(cpu)", "value": "<sfr/regCPU.sfr>", "functionLike": true,
 "usedForParser": true, "example": "#include __SFRFILE__(__CPU__)"}
```

**[FACT] `usedForParser: true` means it changes which code the parser sees** — and it is used in an
`#include` directive. **A TU doing `#include __SFRFILE__(__CPU__)` cannot be preprocessed at all
without function-like macro support.** `MacroDef{name,value}` cannot express it.

**[OPINION] This is the same class of bug as the `__x86_64__` one that started M20** — the engine
would take a different path than the real compiler. It is dormant only because no analysed project
sets `--cpu` yet.

---

## Q5 — Probe compatibility

### Definedness: ✅ **preserved naturally, losslessly**

**[MEASURED]** `gcc -dM -E -` → 422 macros:
- **not defined** → **absent** (`__STDC_NO_ATOMICS__`, `__STDC_NO_THREADS__`, `__STDC_NO_VLA__`)
- **defined, empty** → `#define X ` — **[MEASURED] 2 real cases**: `__REGISTER_PREFIX__`,
  `__USER_LABEL_PREFIX__`
- **defined, value** → `#define X 1`

**[FACT] All three states are directly observable in `-dM` output.** A `MacroProbeBackend` maps them
onto `{absent}` / `{name,""}` / `{name,value}` with **no lossy conversion**.

### Function-like: ❌ **LOSSY — this is the blocker**

**[MEASURED] GCC emits 11 function-like predefined macros:**
```
#define __INTMAX_C(c) c ## LL
#define __INT8_C(c) c
#define __INT64_C(c) c ## LL
#define __UINT64_C(c) c ## ULL
#define __INT32_C(c) c
```
**[FACT]** Parsing `#define __INT8_C(c) c` into `{name, value}` forces a choice between
`name="__INT8_C(c)"` (name contains parameters — unusable for `#ifdef`) or `name="__INT8_C",
value="(c) c"` (silently wrong expansion). **Both are lossy.**

**[OPINION] So the probe is *sound for definedness* and *unsound for function-like macros* — and the
unsoundness is in the model it must write into, not in `-dM`.** That directly answers the ADR's
own criterion ("can the probe represent it without lossy conversion?"): **not today.**

---

## Q6 — Impact

| Area | Affected? |
|---|---|
| **Internal representation** | ✅ **`MacroDef` gains `params`** |
| **`render_environment()`** | ✅ must be able to emit function-like (TASKING `__SFRFILE__`) |
| **`MacroProbeBackend`** | ✅ becomes lossless for GCC's 11 fn-like macros |
| **Cache keys** | ❌ no change — digest covers whatever the representation is |
| **Standard header generation** | ❌ no change — our generated headers use no function-like macros |
| **Frontend / preprocessor** | ⚠️ **[HYPOTHESIS]** it already supports function-like `#define` (the corpus is full of them — `portYIELD()`); only the **seeding path** may be object-like-only. **Verify, do not assume.** |
| **Engine modules** | ❌ none |

**[OPINION] Blast radius: one field, one seeding path.** Smaller than C1 or C3.

---

## Q7 — Can `MacroDef` become a derived immutable value object like `TargetABI`?

**No — and asking the question exposes a category error worth naming in the ADR.**

**[OPINION]**

```
FACTS (what is true)                    ARTIFACTS (what we emit)
  TargetABI                               rendered macro set
  TargetArchitecture      ── render ──►   generated stdint.h / stddef.h
  LanguageDialect                         compat header
  CompilerIdentity
```

`TargetABI`, `TargetArchitecture` and `LanguageDialect` are **facts** — derived from
`BuildCapabilities`, immutable, compiler-neutral. **The macro set is a *rendering* of those facts** —
an **artifact**, on the same side of the line as the generated headers.

- **The rendered macro set** *is* a derived immutable value (the output of `render_environment()`) —
  but it is **not a peer of `TargetABI`**. It is downstream of it.
- **`MacroDef` itself is serialization data** — a datum inside an artifact.

**[OPINION] Promoting `MacroDef` to a fact-peer would invert the architecture**: macros would become
inputs rather than outputs, and we would be back to a hand-maintained macro list — precisely the
`tasking_macros.inc` design that this review series has been dismantling.

---

## FINAL VERDICT

# ➋ `MacroDef` needs ONE additional field — `params`

**Not `is_defined`.** The field I predicted in the last review is **not needed** and would be
actively harmful (two ways to say "undefined").

| Change | Verdict | Evidence |
|---|---|---|
| Add `is_defined` | ❌ **REJECT** | Set membership already encodes it. **[MEASURED]** all 3 states representable today; **[MEASURED]** `-dM` maps onto them losslessly |
| **Add `params[]`** | ✅ **REQUIRED** | **[MEASURED]** GCC emits **11** function-like predefined macros; **[FACT]** TASKING's `__SFRFILE__(cpu)` is `functionLike: true` **and** `usedForParser: true` |
| `__STDC_NO_ATOMICS__` | ⚠️ **DATA defect, not model** | **[FACT]** KB `meaning` contradicts its own `example`; **[FACT]** unverifiable — `ctc` licence-gated |
| `MacroDef` → fact-peer | ❌ **REJECT** | Category error: macros are **artifacts**, not facts (Q7) |

**Minimal change: `MacroDef {name, value}` → `MacroDef {name, params[], value}`** (empty `params` ⇒
object-like). One field. Sufficient for GCC, TASKING, Clang and MSVC.

### The honest meta-finding

**[OPINION] My previous review reached the right conclusion for the wrong reason.** I flagged
`MacroDef` as under-modelled based on `__STDC_NO_ATOMICS__` — and that reasoning was **wrong**: the
model handles definedness fine, and the macro is a *data* bug. But `MacroDef` **is** under-modelled,
for a reason I had not noticed: **function-like macros**.

**[OPINION] I only found this by reading the KB and `gcc -dM` instead of reasoning about them** —
the same lesson as the adversarial review (which found its defects by reading
`tasking_macros.inc`), and the same failure mode catalogued in `TASKING_ENGINE_SNAPSHOT.md` §9.6:
**every wrong conclusion in this project has come from reasoning where measuring was available.**

**[OPINION] ADR-016 has now reached a fixed point** — three review rounds have converged on
**C1** (ownership), **C3** (+`LanguageDialect`, subsuming C2), and **this** (+`MacroDef::params`).
The last round found **one** defect rather than three, and it is one field wide. **Further review is
unlikely to pay for itself; implementation should begin.**
