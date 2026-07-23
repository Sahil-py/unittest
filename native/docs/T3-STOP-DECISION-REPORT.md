# T3 — STOP: Engineering Decision Report

**T3 halted before implementation. No code written. No files changed.**

**Reason.** `LanguageDialect` cannot be derived honestly: **`BuildCapabilities` exposes no language
selection**, and unlike T2 the correct answer **is knowable** — so shipping without the input would
produce a resolver that is silently wrong rather than merely incomplete.

Date: 2026-07-16 · Triggered by the T3 stop condition:
> *"If the architecture cannot honestly support T3 without first adding fields to BuildCapabilities,
> STOP immediately and produce an Engineering Decision Report instead of implementing."*

---

## 1. What is missing — exactly

**[FACT] Every field in `build_capabilities.h`:**
```cpp
bool     char_unsigned       = false;   // --uchar
bool     signed_bitfields    = false;   // --signed-bitfields
bool     integer_enumeration = false;   // --integer-enumeration
Tradeoff tradeoff            = Tradeoff::Default;
```
**Four fields. All ABI-affecting. No language selection of any kind.**

**[FACT] What ADR-016 §3.7 requires `LanguageDialect` to carry**, and where each input would come
from:

| Field | Needs input | In `caps`? | Derivable today? |
|---|---|---|---|
| `iso_version` | **`--iso`** | ❌ **ABSENT** | ❌ **NO** |
| `extensions[]` (GNU) | **`--language=+gcc`** | ❌ **ABSENT** | ❌ **NO** |
| `extensions[]` (DSP-C) | — (documented unconditional) | n/a | ✅ yes |
| `hosted` | — (documented "always 0") | n/a | ✅ yes |
| `absent[]` (threads) | — (documented) | n/a | ✅ yes |
| `absent[]` (atomics) | — | n/a | ⚠️ **KB self-contradictory** (see §5) |
| `__STDC__` strict flag | **`--language`** | ❌ **ABSENT** | ❌ **NO** |

**Two of the four ADR-mandated fields cannot be derived at all.** `resolve_language(caps)` would be
a function of `caps` that never reads `caps`.

---

## 2. Why this is NOT the same as T2 — the decisive difference

**[OPINION] This is the whole reason I am stopping rather than repeating T2's pattern.**

| | **T2 (architecture)** | **T3 (language)** |
|---|---|---|
| Documented default | `tc1.8` ✅ | `C17` ✅ |
| Override input in `caps` | ❌ absent | ❌ absent |
| **Is the override KNOWABLE?** | ❌ **NO** — the KB says the toolset *"derives the core from the processor"* but **never publishes the table** | ✅ **YES — fully documented** |
| Consequence of shipping without it | **Inert.** Even with the field we could not do better. | 🔴 **Silently wrong.** We would ignore an input whose correct answer we already know. |

**[FACT] The `--iso` mapping is completely documented** in `predefined_macros.json`:
```
"__STDC_VERSION__": "201710L | 201112L | 199901L | 199409L"
"meaning": "ISO C version: C17=201710L, C11=201112L, C99=199901L, C90=199409L.
            Follows --iso. Default C17."
```
and `compiler_profile.json`: `"supportedCStandards": ["C90","C99","C11","C17"]`,
`"defaultCStandard": "C17"`.

**[OPINION] T2's missing field was harmless because the data behind it did not exist. T3's missing
field is the *only* thing standing between us and a correct answer.** Returning `C17`
unconditionally would mean: a user compiles with `--iso=99`, we analyse as C17, `__STDC_VERSION__`
renders `201710L`, and every `#if __STDC_VERSION__ >= 201112L` takes **the wrong branch** — which is
**exactly the `BaseType_t` failure that started M20**, reproduced in a new place with full knowledge.

**This is also precisely what the task forbade:** *"Do NOT silently assume C17, GNU17, hosted,
freestanding, or any compiler defaults."*

---

## 3. Why I cannot work around it

Every alternative fails against an existing rule:

| Workaround | Verdict |
|---|---|
| Return the documented default (`C17`), ignore `caps` | ❌ **Forbidden by the task**, and §2 shows it is silently wrong once `--iso` is used. A resolver that ignores its only input is not a derivation. |
| Put language facts on `CompilerIdentity` | ❌ **ADR §3.7 explicitly rejects this.** Features depend on `caps` (`--iso=c99` ⇒ atomics do not exist); identity is defined as a **leaf, immutable per project**. Identity cannot change because the user passed a flag. |
| Put them on `TargetArchitecture` | ❌ Category error. TriCore hardware has no opinion about `<threads.h>`. |
| New `LanguageSelection` input type beside `caps` | ❌ **Over-design** — it would always travel with `caps`, never be used without it, and be cached with it. *A type that always travels with another type is a field.* (Same argument that killed `TargetSelection` in the T2 report.) |
| Read `--iso` from somewhere else | ❌ Nowhere else has it. `GccDwarfConfig.target_flag` is host/validation config (**§7 forbids**). |
| Return `Unknown` for everything | ⚠️ Honest but **pointless** — it would render no `__STDC_VERSION__` for TASKING, losing a fact we *do* know (its documented default), and T3 would deliver nothing. |

---

## 4. Recommendation — the smallest change

**Add language selection to `BuildCapabilities`, as ADR-016 Revision 3 §3.4.2 already authorises**
(*"Language selection | ISO version + dialect/extension switches | `resolve_language` | ⏳ T3"*).

**[OPINION] Fully neutral — this satisfies ADR-001 more cleanly than the target selector does**,
because language selection has a genuine neutral taxonomy (unlike device proper nouns):

```cpp
// Neutral ISO C selection. Unspecified => the profile's DOCUMENTED default applies.
enum class IsoCStandard : std::uint8_t { Unspecified = 0, C90, C99, C11, C17, C23 };

struct BuildCapabilities {
    // ... existing four fields unchanged ...

    IsoCStandard iso            = IsoCStandard::Unspecified;  // --iso / -std / /std
    bool         strict_iso     = false;                      // --language (strict) => __STDC__ 1
    bool         gnu_extensions = false;                      // --language=+gcc / -std=gnu17
};
```

**Why this shape:**
- **Enums and bools — no raw flag strings.** The engine never sees `--iso`; M2 maps
  `--iso=99` → `iso = C99`, exactly as `--uchar` → `char_unsigned`. **ADR-001 fully satisfied.**
- **`Unspecified` preserves INV-6.** It means *"the user did not state one"*, so the profile applies
  its **documented** default (TASKING → C17, `[FACT]` `"defaultCStandard": "C17"`) — and
  `standard-c`, which documents **no** C standard, yields **Unknown** and renders nothing.
  Unspecified ≠ a guessed C17.
- **`constexpr defaults()` and the defaulted `operator==` survive**, so the §9 cache key is unaffected.
- **Immediately consumable**, unlike a target selector.

### On `target_selector` (ADR §3.4.2 also lists it for T3)

**[OPINION] Recommend deferring it.** The T2 report established it is **inert**: no published
cpu→core table means it cannot change any behaviour. Adding an unusable field is speculation
(**Rule: prefer derivation; never ship what nothing can consume**). If you prefer a single
charter-widening commit, add both — but `target_selector` will sit unread until a verified table or
a `ctc`/`-dumpmachine` probe exists. **Owner's call.**

---

## 5. A second blocker inside T3's scope — `absent[]` for atomics

**[FACT]** `predefined_macros.json`:
```json
{"name": "__STDC_NO_ATOMICS__", "value": "0",
 "meaning": "(C11/C17) Expands to 0: atomic types and <stdatomic.h> ARE supported.",
 "example": "#if !defined(__STDC_NO_ATOMICS__)"}
```
**The `meaning` contradicts its own `example`.** If it is defined (to `0`), then
`!defined(__STDC_NO_ATOMICS__)` is **false** — concluding *"atomics NOT supported"*, the opposite of
the stated meaning. **[FACT]** GCC confirms the ISO idiom: it emits **no** `__STDC_NO_ATOMICS__` at
all because it *supports* atomics.

**[HYPOTHESIS]** Either TASKING has a vendor quirk, or our KB recorded *"not defined"* as *"defined
to 0"*. **[FACT] Unverifiable — `ctc` is licence-gated and must never be faked.**

**[OPINION] Impact on T3: `LanguageDialect::absent[]` cannot state the atomics fact.** I will
populate `Threads` (documented unambiguously) and **omit atomics**, recording it as unknown —
**unless** you rule otherwise. This does not block T3; §1 does.

---

## 6. Decision requested

**One line unblocks T3:**

- **(A) Approve the `BuildCapabilities` language fields above** (`iso`, `strict_iso`,
  `gnu_extensions`) → I implement T3 in full: `LanguageDialect` + `resolve_language(caps)` honouring
  `--iso`, TASKING documented defaults on `Unspecified`, `standard-c` → Unknown.
  **Also state whether to add `target_selector` now (inert) or defer.**
- **(B) Reject the fields** → T3 is reduced to a `resolve_language()` that ignores `caps` and returns
  documented defaults. **[OPINION] I do not recommend this**: it contradicts the task's own
  prohibition on assuming defaults, and reproduces the M20 wrong-branch failure the moment anyone
  uses `--iso`.
- **(C) Defer T3** and proceed elsewhere.

**Still open from earlier, and relevant here:**
- **T2-3** — the contract gate demands *"3143/0 unchanged"* **and** *"add unit tests"*; mutually
  exclusive. `resolve_language` is untestable until this is resolved. **Recommend re-baselining to
  `3143 + N`.**
- **T1-1** — code says `VX-toolset`; KB says `SmartCode / 10.2r1`. **Which source is authoritative
  when code and KB disagree?** This will recur at T3 (`defaultCStandard` comes from the same KB).

**Nothing was implemented. T1 and T2 are untouched and remain accepted.**
