# ADR-016 — Minimality Review (final review before implementation)

**Mission: make the model SMALLER, not richer.**
**Verdict: (4) — but minimally: exactly ONE new concept, plus one ownership change.**
**ADR not modified. Nothing implemented.**

Date: 2026-07-15

---

## Q1 — C1: prove `TargetArchitecture` must be derived

### Current ownership (ADR-016 as written)

```
BuildCapabilities   { --uchar, --iso, --cpu=tc33x, -D… }     <- switch stored here
TargetArchitecture  { family=TriCore, variant=tc33x, … }     <- SAME FACT stored here
```
**[FACT]** Two copies. Nothing reconciles them. Violates the ADR's own Rule 2.

### Proposed ownership

```
BuildCapabilities   { --uchar, --iso, --cpu=tc33x, -D… }      <- the ONLY input. THE REQUEST.
        │
        ├── profile.resolve_abi(caps)          -> TargetABI            (ADR-015, exists)
        └── profile.resolve_architecture(caps) -> TargetArchitecture   (NEW — same pattern)
                { family=TriCore, variant=tc1.8-core, options={FPU} }   THE ANSWER.
```

### Why no information is lost — and why information is *gained*

**[FACT]** `--cpu=tc33x` is the raw switch. `__CORE_TC18__` requires knowing **tc33x has a TC1.8
core**. That mapping is *compiler knowledge* — it lives nowhere else and belongs to the profile by
ADR-002.

| Fact | Before | After |
|---|---|---|
| the user typed `--cpu=tc33x` | caps ✅ | caps ✅ (unchanged) |
| tc33x ⇒ TriCore family | duplicated/implicit | **derived by profile** ✅ |
| tc33x ⇒ TC1.8 core (`__CORE_TC18__`) | **nowhere** ❌ | **derived by profile** ✅ |
| tc33x ⇒ has FPU (`__FPU__`) | **nowhere** ❌ | **derived by profile** ✅ |

**[OPINION] Nothing is lost; two facts that had no home are gained.** Deriving is strictly stronger
than storing, because the `cpu → {family, core, FPU}` table is exactly the compiler-specific
knowledge ADR-002 says belongs in the profile.

### Can it be immutable and derived rather than stored state?

**Yes — and the precedent is exact.** `ResolvedAbiModel` is already returned **by value**, immutable,
from `resolve_abi(caps)`. ADR-015's reasoning transfers verbatim:

> *"a profile does not HAVE an ABI — resolve_abi(capabilities) DERIVES one."*

**[OPINION] A profile does not HAVE an architecture either. `--cpu` selects it.** ADR-016 stated the
ADR-015 principle and then failed to apply it one line later. C1 is not a new insight — it is
**finishing ADR-015**.

### ⚠️ The subtlety this exposes (and it protects the host≠target invariant)

**[FACT]** If `caps` carries no target selection, `resolve_architecture(caps)` has no input — and
Rule 6 says unknown must stay unknown. So `standard-c` with empty caps yields **arch = Unknown**, and
`__x86_64__` is **not** emitted → FreeRTOS stays broken.

**[OPINION] This is correct, not a flaw.** The target must be *stated*, and a native GCC's default
target is a property of **the installed toolchain**, not of our host. The clean source is a **probe**:
```
gcc -dumpmachine  ->  x86_64-w64-mingw32   ->  family=X86_64
```
**[OPINION] This is a genuinely satisfying result:** the ADR's §8 probe architecture supplies the
default target, so `__x86_64__` is *measured from the compiler*, never *inferred from our host*. C1
therefore **strengthens** the §7 invariant instead of straining it.

**C1 verdict: an OWNERSHIP change. No new type. `TargetArchitecture` already exists in ADR-016 —
only its provenance changes (configured → derived).**

---

## Q2 — C2: three designs for `__STDC_NO_THREADS__` / `__STDC_NO_ATOMICS__`

### The decisive test: **do these facts depend on `BuildCapabilities`?**

**[FACT] Yes.** `--iso=c99` ⇒ atomics/threads do not exist in the language at all. `--iso=c11` ⇒ they
may. **The feature set is a function of (compiler, options)** — not of the compiler alone.

| | **A) inside `CompilerIdentity`** | **B) flags on `CompilerEnvironment`** | **C) new `CompilerFeatureSet`** |
|---|---|---|---|
| **Cohesion** | ❌ **Broken.** Identity = *a name* (vendor+version). Features = *behaviour under options*. | ⚠️ Env is a bundle; a flag bag is "fact-ish" | ✅ single purpose |
| **Coupling** | 🔴 **Fatal: forces `CompilerIdentity` to depend on `caps`** | ✅ none new | ✅ low |
| **Extensibility** | ❌ identity becomes a grab-bag | ⚠️ flat flags don't version/parameterise | ✅ |
| **Responsibilities** | **2** (naming + capability) | 1 (bundling) | 1 |
| **Verdict** | 🔴 **REJECT** | ⚠️ partial | ⚠️ but is it *its own* concept? |

**[OPINION] Design A is disqualified outright.** `CompilerIdentity` is defined (ADR §3.1) as
*immutable for a project, dependencies: none — it is a leaf*. Making it caps-dependent destroys both
properties. **A compiler's identity cannot change because the user passed `--iso=c99`.**

### The unification that shrinks the model

**[FACT] Look at what these macros actually say:**

| Macro | Plain meaning |
|---|---|
| `__STDC_VERSION__ 201710L` | the ISO version in force |
| `__STDC_HOSTED__ 0` | **freestanding** implementation |
| `__STDC_NO_THREADS__ 1` | this implementation does **not provide `<threads.h>`** |
| `__STDC_NO_ATOMICS__` | this implementation does **not provide `<stdatomic.h>`** |
| `__DSPC__ / __DSPC_VERSION__` | the **DSP-C dialect** is in force |

**[OPINION] These are all one fact family: *which variant of the C language, with which optional
parts, is in force for this compilation*.** `__STDC_NO_THREADS__` is not a separate "feature" concept
— it is a **negative conformance statement about the language variant**, and the C standard defines
it in exactly those terms.

**Therefore C2 and C3 are the same wound and need ONE answer, not two.** A separate
`CompilerFeatureSet` **plus** a `LanguageDialect` would be **two** new concepts describing one thing.

**Recommendation: neither A nor C. A single derived language-variant fact (see Q3), which subsumes
C2.**

---

## Q3 — C3: standard vs dialect — and is it universal?

### Is it a standard problem or a dialect problem?

**[FACT] Both — they are orthogonal axes, and every compiler has both.**

| Compiler | ISO version axis | Dialect/extension axis | Conformance axis |
|---|---|---|---|
| **GCC** | `-std=c17` | `-std=**gnu**17` ⇒ `__STRICT_ANSI__` **undefined** | `__STDC_HOSTED__ 1` |
| **Clang** | `-std=c17` | `-std=gnu17`, `__STRICT_ANSI__` | hosted |
| **MSVC** | `/std:c17` | MS extensions (`/Za` disables) | hosted |
| **TASKING** | `--iso=17` ⇒ `201710L` | **DSP-C** ⇒ `__DSPC__` | **`__STDC_HOSTED__ 0`**, `__STDC_NO_THREADS__` |
| **IAR** | `--c89` / C11 | IAR extensions (`-e`) | freestanding |
| **Green Hills** | `--c99` etc. | GHS extensions | freestanding |

**[FACT] GCC itself proves the axes are independent:** `-std=c17` and `-std=gnu17` select the **same
ISO version** with **different dialects**, and GCC signals the difference with a *separate* macro
(`__STRICT_ANSI__`). **[OPINION] So this is not a TASKING quirk. It is universal, and ADR-016's
single ISO-version scalar is under-modelled for every compiler on the list — TASKING merely made it
visible first because DSP-C is loud.**

### Should `LanguageStandard` and `LanguageDialect` be separate types?

**No.** They are two fields of one fact, always resolved together from the same input (`--iso`,
`-std`, `/std`), always rendered together. Splitting them creates two objects that can never
meaningfully exist apart — the definition of false decomposition.

**One derived value:**
```
profile.resolve_language(caps) -> LanguageDialect {
      iso_version   : 201710L
      extensions[]  : { DspC, 200001L }        <- __DSPC__, __DSPC_VERSION__
      hosted        : false                    <- __STDC_HOSTED__ 0
      absent[]      : { Threads }              <- __STDC_NO_THREADS__
}
```
**[OPINION]** Same shape as ABI and architecture: **derived from caps, immutable, rendered by the
profile.** Three facts, one object, one resolve step — *not* three new concepts.

---

## Q4 — Fact vs spelling for the problem macros

**The instruction was: if no underlying fact exists, say so. Do not invent one.**

| Macro | Underlying fact | Exists? |
|---|---|---|
| `__DSPC__ 1` | "the DSP-C dialect extension is in force" | ✅ **real** — a documented language extension |
| `__DSPC_VERSION__ 200001L` | "DSP-C revision 2000.01" | ✅ **real** — a version of that extension |
| `__STDC_NO_THREADS__ 1` | "this implementation does not provide `<threads.h>`" | ✅ **real** — defined by ISO C itself |
| `__STDC_NO_ATOMICS__` | "this implementation does not provide `<stdatomic.h>`" | ✅ **real** — defined by ISO C |
| `__STDC_HOSTED__ 0` | "this is a freestanding implementation" | ✅ **real** — defined by ISO C |

**[OPINION] The principle survives intact. No macro here required an invented fact** — which is a
meaningful result, because it means the facts-vs-spellings thesis is not the thing that broke; only
the *inventory* of fact types was incomplete.

### 🔴 But Q4 exposes a NEW defect in the macro model itself

**[FACT]** Our KB records `{"__STDC_NO_ATOMICS__", "0"}`.

**[FACT]** ISO C says `__STDC_NO_ATOMICS__` is defined **only if** the implementation does *not*
support atomics. The conforming test is `#ifdef`.

**[OPINION] Therefore `#define __STDC_NO_ATOMICS__ 0` means "NO ATOMICS" to every conforming
`#ifdef` test — the exact opposite of what a value of `0` suggests to a human reader.** Either
TASKING really does this (a vendor quirk), or — **[HYPOTHESIS], and I think more likely** — our
knowledge base recorded *"not defined"* as *"defined to 0"* during extraction from
`predefined_macros.json`. **Cannot be verified: `ctc` is licence-gated and must never be faked.**

**[FACT] This reveals a model gap independent of C1–C3:** `MacroDef {name, value}` **cannot
distinguish**:
1. not defined at all
2. `#define X` (defined, empty replacement)
3. `#define X 0`

For `__STDC_NO_ATOMICS__`, cases 1 and 3 are **semantically opposite**. **[OPINION]** The macro model
needs *definedness* as a first-class state, not an empty string. Small, but it is a correctness bug
hiding in a data structure — and this project's history says those are the expensive kind.

---

## Q5 — Minimality test: solve C1+C2+C3 with **no** new top-level types

| Attempt | Result |
|---|---|
| **C1 with no new type** | ✅ **SUCCEEDS.** `TargetArchitecture` already exists in ADR-016; only provenance changes (configured → `resolve_architecture(caps)`). **Zero new types.** |
| **C2+C3 → put language facts in `BuildCapabilities`** | ❌ **FAILS.** Caps is the *request* (`--iso=17`). `__STDC_NO_THREADS__` is a *consequence* the compiler decides. Storing an answer in the input object is the C1 error again. |
| **C2+C3 → put them in `CompilerIdentity`** | ❌ **FAILS.** Q2: forces identity to depend on caps, destroying "leaf, no dependencies, immutable per project". |
| **C2+C3 → put them in `TargetABI`** | ❌ **FAILS.** ABI = widths/alignments. `__DSPC__` is not a width. Would make `ResolvedAbiModel` a grab-bag and pollute the one part of M1 that is empirically validated. |
| **C2+C3 → put them in `TargetArchitecture`** | ❌ **FAILS.** TriCore hardware has no opinion about `<threads.h>`. Category error. |
| **C2+C3 → flat fields on `CompilerEnvironment`** | ⚠️ **WORKS, but…** env is a *bundle*; the facts must still be **derived** by `profile.resolve_language(caps)`, and that function must return *something*. That return value **is** `LanguageDialect` — whether or not we name it. **Naming it costs nothing and hides nothing.** |
| **C2+C3 → two types (`CompilerFeatureSet` + `LanguageDialect`)** | ❌ **REJECTED as over-design.** Q2/Q3 prove they are one fact family, always resolved together from `--iso`/`-std`. |

**[OPINION] Conclusion: exactly ONE new concept survives the minimality test — `LanguageDialect`.**
Every smaller alternative fails for a *structural* reason (wrong owner, wrong category, or an input
object storing an output), not a stylistic one. Four alternatives were tried and each fails on a
principle already in the ADR.

### Net effect on the model size

| | ADR-016 as written | After this review |
|---|---|---|
| New concepts | Identity, Architecture, Environment = **3** | Identity, Architecture, **LanguageDialect**, Environment = **4** |
| Configured facts | Identity, **Architecture** | Identity only |
| **Derived facts** | ABI | ABI, **Architecture**, **LanguageDialect** |

**[OPINION] The model gained one concept but became more uniform**: three facts now derive from
`caps` through one repeated pattern (`profile.resolve_X(caps) -> immutable X`), and only
`CompilerIdentity` is configured/probed. **That regularity is worth more than the one type it costs**
— and it is the shape ADR-015 already established, so nothing new is being invented.

---

## Q6 — Implementation impact

| Area | Impact |
|---|---|
| **`CompilerProfile`** | **+2 virtuals**: `resolve_architecture(caps)`, `resolve_language(caps)`. Both mirror the existing `resolve_abi(caps)`. Both profiles implement. |
| **`CompilerEnvironment`** | **+1 field** (`language`). Architecture is now derived rather than injected. |
| **`render_environment()`** | **Signature unchanged** (`(env, sink)`). Gains cases for `__STDC_VERSION__`, `__DSPC__`, `__STDC_NO_*`, `__CORE_TC18__`, `__FPU__`. |
| **Generated headers** | ⚠️ **AFFECTED — and this matters for M-1.** `hosted=false` is precisely the fact that governs whether hosted-only headers exist. **[OPINION] M-1 (`string.h`) must consult `LanguageDialect.hosted` — this review just gave M-1 its missing input.** |
| **Macro probes** | Mechanism unchanged. **Gains `gcc -dumpmachine`** as the architecture probe (Q1). |
| **Cache key** | **Conceptually unchanged** — still `digest(environment) + generator_version`. The digest now covers a `language` field; architecture becomes derived, so the key becomes *more* honest. |
| **Migration plan** | Shape unchanged. Stage 2 becomes "derive architecture"; a **Stage 2b** adds "derive language". Stages 1/3/4/5/6 unchanged. **Every stage still leaves the engine compiling.** |
| **Frontend / Semantic / Analysis / Strategy / Generation / Execution** | **NOTHING.** No engine module changes. |

**[OPINION] The blast radius is confined to `Profile/` plus one field on the environment.** That the
review's findings do not escape M1 is itself evidence the ADR's boundaries were drawn correctly.

---

## Q7 — Final recommendation

# ➍ ADR-016 requires new domain concepts — but exactly ONE

**Precisely:**

| Change | Class | Detail |
|---|---|---|
| **C1** | **(3) internal ownership change** | `TargetArchitecture`: configured → **derived** via `resolve_architecture(caps)`. **No new type.** Finishes ADR-015. |
| **C2 + C3** | **(4) one new domain concept** | **`LanguageDialect`** `{iso_version, extensions[], hosted, absent[]}`, derived via `resolve_language(caps)`. **Subsumes C2** — no separate `CompilerFeatureSet`. |
| **N3** | **(2) wording** | `__STDC_HOSTED__` is now sourced (`LanguageDialect.hosted`), not guessed. **Resolved by C3.** |
| **N1, N2, N5** | **(2) wording** | Clang compatibility spellings; MSVC 4th version component; name calling conventions as a non-goal. |
| **NEW (Q4)** | **(3) ownership/model** | `MacroDef` must express **definedness** (not-defined vs defined-empty vs defined-to-0). Semantically opposite for `__STDC_NO_ATOMICS__`. |

**[OPINION] Why this is the smallest architecture that still explains every observed compiler:**

- **Three of four changes cost no new types.** C1 is provenance; N1/N2/N3/N5 are wording; Q4 is a
  field on an existing struct.
- **One new concept is irreducible.** Five placements were attempted (Q5); each fails on a principle
  already in the ADR (wrong owner / category error / input storing output).
- **It explains every compiler on the list** — GCC's `-std=c17` vs `gnu17`, MSVC's `/Za`, IAR's `-e`,
  TASKING's DSP-C — via the **same** two orthogonal axes. **[OPINION]** This is the strongest signal
  that `LanguageDialect` is a real domain concept and not a TASKING accommodation: **GCC needs it
  too, and we simply never looked** (`__STRICT_ANSI__` is GCC's own dialect macro).
- **It makes the model more uniform, not less:** `caps → resolve_{abi, architecture, language} →
  immutable facts → env → render`. One pattern, three instances, established by ADR-015.

**Recommendation: update ADR-016 with C1 + one new concept (`LanguageDialect`) + the wording items,
then implement.** Do **not** add `CompilerFeatureSet`. Do **not** split standard from dialect.

**[OPINION] One caution for whoever updates the ADR.** Stage 3's gate ("TASKING renders
byte-identically") is still the real test — but Q4 shows it may be **unmeetable as literally
stated**, because our recorded `__STDC_NO_ATOMICS__ 0` may itself be a KB extraction defect and
`ctc` cannot arbitrate. **[OPINION]** The gate should become *"TASKING renders byte-identically, or
every difference is explained and justified in writing"* — otherwise the honest outcome is to
reproduce a bug in order to pass a gate, which is exactly the wrong incentive.
