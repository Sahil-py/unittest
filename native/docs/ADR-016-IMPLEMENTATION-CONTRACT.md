# ADR-016 — Implementation Contract

**Authoritative implementation guide for T1–T11.**
**This is NOT implementation. It is the contract implementation must satisfy.**

ADR-016 is **ACCEPTED and FROZEN** (Revision 2, 2026-07-15). This document exists solely to prevent
**implementation drift**. It adds no architecture and no concepts.

**If this contract and ADR-016 ever disagree, ADR-016 wins and this document is wrong.**

---

# PART 1 — Architectural invariants

Nine invariants. For each: why it exists, how implementation accidentally violates it, how a reviewer
detects that.

### INV-1 — Every fact has exactly one owner

- **Why.** Two copies of one fact silently disagree. **[FACT]** This already happened: ADR-016 Rev 1
  stored `--cpu` in *both* `BuildCapabilities` and `TargetArchitecture` (defect C1).
- **Accidental violation.** "I'll cache the cpu string on the profile so I don't have to pass caps
  around." Convenience copies are the whole failure mode.
- **Reviewer detects.** Grep the new type for any field that also exists on `BuildCapabilities`. Ask:
  *if these two disagree, which is right?* If the answer isn't instant, INV-1 is broken.

### INV-2 — Derived facts are immutable values, returned by value

- **Why.** ADR-015: *"a profile does not HAVE an ABI — `resolve_abi(caps)` DERIVES one."* Applies
  identically to `resolve_architecture()` and `resolve_language()`.
- **Accidental violation.** Storing the result in a profile member (`arch_`, `dialect_`) "to avoid
  recomputation". That instantly re-creates INV-1 *and* breaks per-capabilities correctness.
- **Reviewer detects.** Any non-`const` member on a profile holding a derived fact. Any
  `resolve_*()` returning a reference or pointer. **`CompilerProfile` is process-wide, immutable and
  shared across threads — a mutable cache is also a data race.**

### INV-3 — Artifacts are rendered from facts, never hand-maintained

- **Why.** The macro set and the generated headers are **outputs**. `tasking_macros.inc` is a
  hand-maintained input; that is the design being replaced.
- **Accidental violation.** Keeping `tasking_macros.inc` "just for the ones that don't fit". Every
  such macro is a fact we failed to model, hidden as data.
- **Reviewer detects.** After T6, does any hand-written macro list survive? Does `render_environment`
  ever read a static table it didn't derive?

### INV-4 — `CompilerProfile` renders spellings; nothing else may know one

- **Why.** ADR-002: the profile is *the single door* for compiler-specific knowledge. Compiler
  knowledge **inside** a profile is the design working; **anywhere else** it is the design failing.
- **Accidental violation.** `#ifdef __GNUC__` or `if (profile.id() == "gcc")` in Frontend/Semantic/
  Generation — usually added to "just handle this one case".
- **Reviewer detects.** 🔎 **Mechanical check:** grep for `__GNUC__`, `_MSC_VER`, `_M_X64`,
  `__TRICORE__`, `__clang__`, `__x86_64__` outside `native/Profile/`. **Expected result: zero hits.**

### INV-5 — Host never influences parsing, semantics, or layout

- **Why.** **[FACT]** For FreeRTOS/MinGW, target arch **==** host arch **by coincidence**. Deriving
  target facts from the host would pass that corpus and **silently corrupt every cross target**,
  including all of TASKING.
- **Accidental violation.** The seductive one: *"`__x86_64__` is missing — I'll define it from the
  host."* Correct for FreeRTOS. Catastrophic for TriCore. **The corpus we test would not catch it.**
- **Reviewer detects.** Any `#ifdef _WIN32` / `sizeof(void*)` / host-arch query reachable from
  `resolve_*` or `render_environment`. **Structural backstop:** `Profile/` must not link
  `Execution/` — if it starts to, the invariant is already gone.

### INV-6 — Unknown is preferable to guessed

- **Why.** Rule 6. **[FACT]** Precedent already shipped: `wchar_t` is deliberately undefined because
  the ABI does not state its width; an unrepresentable width is **omitted**, not approximated.
- **Accidental violation.** `family = caps.cpu.empty() ? X86_64 : …` — a default that looks harmless
  and is a guess. Or emitting `__STDC_HOSTED__ 1` because "most compilers are hosted".
- **Reviewer detects.** Every default value in a `resolve_*`. Ask: *is this derived, configured, or
  invented?* If invented → **emit nothing** and let it fail visibly.

### INV-7 — Definedness is presence in the collection

- **Why.** Set membership already encodes it; a flag creates **two ways to say "undefined"** — INV-1
  again. **[MEASURED]** `gcc -dM` maps losslessly: absent ⇒ undefined; `#define X ` ⇒ `{name,{},""}`.
- **Accidental violation.** Adding `is_defined`, or "helpfully" skipping `{name, {}, ""}` as an empty
  entry — which silently converts *defined-empty* into *undefined*. **These are opposite facts.**
- **Reviewer detects.** Any `is_defined`/`undefined` flag on `MacroDef`. Any `if (value.empty())
  continue;` in the seeding path.

### INV-8 — Every fact carries a Confidence (ADR-013)

- **Why.** A probed fact must outrank an assumed one. **[FACT]** `Assumed` → `Verified` **only** via
  a probe.
- **Accidental violation.** Defaulting new facts to `Verified` because "we know GCC is 16".
  Documentation is `Documented`, not `Verified`.
- **Reviewer detects.** Any `Confidence::Verified` not written by a probe backend.

### INV-9 — Licence-gated compilers are never faked

- **Why.** **Standing project constraint.** TASKING `ctc` is unavailable; its facts stay
  `Documented`. A backend returns structured errors when unavailable and **never fakes success**.
- **Accidental violation.** A "probe" for TASKING that returns the KB values and marks them
  `Verified`. That is forgery wearing a probe's clothes.
- **Reviewer detects.** Does any TASKING path produce `Verified`? Does any probe succeed without
  executing a real compiler?

---

# PART 2 — Implementation checklist, T1–T11

**Universal preconditions (every task).** Working tree clean · suite **3143/0** · canary
`sccm_check_AllowedFunc_Status` = **9** · `sccm_assignDefaultValues` = **28**.
**Universal rollback.** Revert that commit; all predecessors stay green.

> ⚠️ **Build traps that will waste hours** (recorded because they already did):
> **[FACT]** There is **no native `.sln`** — build individual `.vcxproj`.
> **[FACT]** `EngineCli` is **ABI-only**: it links `Engine.dll`. A `Profile/` change requires
> **`Engine.vcxproj` to relink**, not just EngineCli.
> **[FACT]** A running `NativeTests.exe` **locks `Engine.dll`** → `LNK1168`, and a filtered build log
> (`Select-String ": error"`) **hides it** — you will then test a **stale binary**.
> **[FACT]** The suite takes **~13 min** and is CPU-bound. It is **not** hung.

### T1 — `CompilerIdentity` **(FIRST)**
- **Pre.** None beyond universal.
- **Changes.** `+Profile/include/profile/compiler_identity.h`; populate in both profiles;
  `Profile.vcxproj`.
- **Forbidden.** Consuming it. Rendering anything. Touching `predefined_macros()`. Any feature set
  (INV-1/ADR §3.7).
- **Gates.** Builds · **3143/0** · **zero behaviour change** (no output differs).
- **Rollback.** Suite ≠ 3143/0, or any output changed.
- **Done.** Type exists, both profiles populate it, nothing reads it.

### T2 — `TargetArchitecture` + `resolve_architecture(caps)`
- **Pre.** T1.
- **Changes.** `+profile/target_architecture.h`; virtual on `CompilerProfile` **defaulting to
  `family = Unknown`**; both profiles implement; `Profile.vcxproj`.
- **Forbidden.** Storing arch on the profile (**INV-2**). Reading `--cpu` anywhere but inside
  `resolve_architecture` (**INV-1**). **Any host query (INV-5).** Defaulting `family` to a real arch
  (**INV-6**).
- **Gates.** Builds · **3143/0** · zero behaviour change · **unit test: `--cpu=tc33x` ⇒
  `{TriCore, tc1.8, FPU}`** · **unit test: empty caps ⇒ `Unknown`**.
- **Done.** `family` is a **closed enum**; `variant` free text (ADR §16 Q2).

### T3 — `LanguageDialect` + `resolve_language(caps)`
- **Pre.** T1.
- **Changes.** `+profile/language_dialect.h`; virtual; both profiles.
- **Forbidden.** Putting features on `CompilerIdentity` (**ADR §3.7 — explicitly rejected**).
  Creating `CompilerFeatureSet` (**rejected as over-design**). Guessing `hosted` (**INV-6**).
- **Gates.** Builds · **3143/0** · **unit test: TASKING ⇒
  `{iso=201710L, hosted=false, ext={DspC 200001L}, absent={Threads}}`**.
- **Note.** **[HYPOTHESIS]** `BuildCapabilities` may already carry the language standard
  (`__STDC_VERSION__` tracks `--iso`). **Verify here.** If absent, add the field — a build switch,
  no architectural decision.

### T4 — `MacroDef::params`
- **Pre.** None.
- **Changes.** `MacroDef` gains `std::vector<std::string> params`; existing call sites pass `{}`.
- **Forbidden.** **`is_defined` (INV-7)**. Promoting `MacroDef` to a fact (**ADR §5.1 rule 1**).
  Dropping empty-valued entries (**INV-7**).
- **Gates.** Builds · **3143/0** · **TASKING macro set byte-identical**.

### T5 — `CompilerEnvironment` + `render_environment(env, sink)`
- **Pre.** T1–T4.
- **Changes.** `+profile/compiler_environment.h`; new virtual **alongside** the existing
  `predefined_macros()`. **Nothing calls it.**
- **Forbidden.** Retiring `predefined_macros()` yet (that is T9). Any consumer.
- **Gates.** Builds · **3143/0**.

### T6 — Migrate TASKING to `render_environment()` 🔴 **THE GATE**
- **Pre.** T5.
- **Changes.** `tasking_profile.cpp` renders from facts; **delete `tasking_macros.inc`** (INV-3).
- **Forbidden.** Keeping any hand-written macro list (**INV-3**). **Weakening the gate to pass.**
- **Gate.** 🔴 **TASKING renders byte-identically, OR every difference is explained and justified in
  writing.**
- **Why worded that way.** **[FACT]** Our KB records `__STDC_NO_ATOMICS__ "0"`, whose `meaning`
  contradicts its own `example`; it may be **our** extraction defect, and **`ctc` cannot arbitrate**
  (**INV-9**). A strict byte gate would incentivise **reproducing a bug to pass a gate**.
- **Rollback.** Any unexplained difference → revert to T5.
- **Done.** Diff of old vs new macro set is empty, **or** each entry has a written justification.
- **[OPINION] This is the task most likely to reveal a bad abstraction.** If TASKING cannot be
  expressed through `render_environment()`, **stop and report** — do not patch around it.

### T7 — Render for `standard-c`/GCC
- **Pre.** T6.
- **Changes.** `standard_c_profile.cpp`: ABI-derived family + `__GNUC__` + `__x86_64__` **only**.
- **Forbidden.** **Modelling all 422 macros (ADR §5 — explicitly rejected).** Adding a macro no
  corpus needs. **Host-derived `__x86_64__` (INV-5).**
- **Gates.** Builds · **3143/0** · **`gcc -dM` equivalence for the modelled subset**.

### T8 — Re-key the generated-include cache
- **Pre.** T5.
- **Changes.** `engine_facade.cpp`: `profile_include_dir` keys on
  `digest(environment) + generator_version`.
- **Forbidden.** Keying on `profile.id()` (**the current ADR-015 violation**).
- **Gates.** Builds · **3143/0** · **test: two capability sets ⇒ two directories**.
- **Note.** **[FACT]** Fixes a **latent bug that exists today**: same profile + different caps ⇒
  different ABI ⇒ **same cached `stdint.h`**.

### T9 — Retire `predefined_macros()`
- **Pre.** T6, T7.
- **Changes.** Remove the flat accessor; `seed_predefined()` consumes the rendered set.
- **Forbidden.** ⚠️ **Any M4 change beyond the seeding path. M4 IS FROZEN** — no parser, no semantic
  model, no span handling.
- **Gates.** Builds · **3143/0**.
- **Note.** **[HYPOTHESIS]** the preprocessor already supports function-like `#define` (the corpus is
  full of them). **Verify; do not assume.**

### T10 — Re-run FreeRTOS Phase 3 🔴 **ACCEPTANCE**
- **Pre.** T7, T9.
- **Changes.** **None — measurement only.**
- **Gate.** 🔴 **`BaseType_t` == 8 bytes.** Then re-measure: 195 functions · 1,123 tests ·
  STUB_SIG 97.3% · CONST_PARAM 42.5%.
- **[FACT] If `BaseType_t` is still 4 bytes, the model is wrong. STOP. Do not patch.**

### T11 — `MacroProbeBackend` **(OPTIONAL)**
- **Pre.** T7.
- **Changes.** `gcc -dM -E`, `gcc -dumpmachine` → `Assumed` → `Verified`.
- **Forbidden.** **A TASKING probe that fakes `ctc` (INV-9).** Marking anything `Verified` without
  executing a real compiler (**INV-8**).
- **Gates.** Probe output agrees with rendered set for the modelled subset.

---

# PART 3 — PR review checklist (human-usable)

Copy into every PR touching T1–T11.

**Ownership & facts**
- □ Added a new owner for an existing fact? *(INV-1)*
- □ Any field duplicated between `BuildCapabilities` and a derived fact? *(INV-1 — this is C1)*
- □ Is a derived fact stored on the profile instead of returned by value? *(INV-2)*
- □ Does any `resolve_*` return a reference/pointer? *(INV-2)*

**Spellings**
- □ 🔎 `grep -rE '__GNUC__|_MSC_VER|_M_X64|__TRICORE__|__x86_64__|__clang__' native/ --exclude-dir=Profile`
  → **must be empty** *(INV-4)*
- □ Does any module branch on `profile.id()`? *(INV-4)*

**Host / target**
- □ Any host query (`_WIN32`, `sizeof(void*)`, host arch) reachable from `resolve_*` or
  `render_environment`? *(INV-5)*
- □ Does `Profile/` link `Execution/`? → **must be no** *(INV-5, structural)*

**Guessing**
- □ Every default in a `resolve_*`: derived, configured, or **invented**? *(INV-6)*
- □ Does anything emit a macro we cannot justify from a fact? *(INV-6)*

**Macros**
- □ Any `is_defined` flag? *(INV-7 — must be no)*
- □ Any `if (value.empty()) continue;` in the seeding path? *(INV-7 — converts defined-empty into
  undefined; opposite facts)*
- □ Any hand-written macro list surviving? *(INV-3)*

**Confidence**
- □ Any `Verified` not written by a probe? *(INV-8)*
- □ Any TASKING path claiming `Verified`? *(INV-9 — must be no)*

**Discipline**
- □ Does this commit change **more than one** ownership layer? *(PART 5)*
- □ Was a gate weakened to make this pass? *(PART 5 — automatic reject)*
- □ Was an ADR edited in this PR? *(PART 5 — automatic reject)*
- □ Build log **unfiltered** and free of `LNK1168`? *(stale-binary trap)*

---

# PART 4 — Regression contract

## Baselines (must not move unless a gate explicitly says so)

| Baseline | Value |
|---|---|
| Native suite | **3143 passed / 0 failed**, ~13 min |
| Canary `sccm_check_AllowedFunc_Status` | **9 tests** |
| `sccm_assignDefaultValues` | **28 tests** |
| TASKING macro set | **byte-identical to `tasking_macros.inc`** (11 entries) until T6 |
| FreeRTOS | 195 functions · 1,123 tests · 0/186 build · STUB_SIG **97.3%** · CONST_PARAM **42.5%** |
| `BaseType_t` (FreeRTOS, ours) | **4 bytes** — WRONG; **T10 must make it 8** |

## Which validation each task requires

| | Native 3143/0 | TASKING canary (9/28) | TASKING macro set | Generated headers | FreeRTOS re-measure | `gcc -dM` equivalence | Cache behaviour |
|---|---|---|---|---|---|---|---|
| **T1** | ✅ | ✅ | ✅ unchanged | — | — | — | — |
| **T2** | ✅ | ✅ | ✅ unchanged | — | — | — | — |
| **T3** | ✅ | ✅ | ✅ unchanged | — | — | — | — |
| **T4** | ✅ | ✅ | 🔴 **byte-identical** | — | — | — | — |
| **T5** | ✅ | ✅ | ✅ unchanged | — | — | — | — |
| **T6** | ✅ | ✅ | 🔴 **THE GATE** | ✅ unchanged | — | — | — |
| **T7** | ✅ | ✅ | ✅ unchanged | ✅ | — | 🔴 **required** | — |
| **T8** | ✅ | ✅ | — | ✅ | — | — | 🔴 **2 caps ⇒ 2 dirs** |
| **T9** | ✅ | ✅ | ✅ unchanged | ✅ | — | ✅ | — |
| **T10** | ✅ | ✅ | — | — | 🔴 **ACCEPTANCE** | ✅ | — |
| **T11** | ✅ | ✅ | — | — | — | 🔴 probe == rendered | — |

**[OPINION] The TASKING canary runs on every task, including tasks that "cannot possibly affect
TASKING".** That is the point: **[FACT]** this project's dominant failure mode is a change that looks
unrelated and silently isn't.

---

# PART 5 — Implementation discipline

1. **Never change two ownership layers in one commit.** If a commit touches both
   `BuildCapabilities` and a derived fact, split it. Bisect must be able to name the layer.
2. **Every commit leaves the engine compiling and the suite at 3143/0.** T1–T5 are **inert**: they
   ship no behaviour change at all.
3. **Every behavioural change requires corpus evidence.** ADR-016 is frozen: *"changes require
   evidence from a corpus, not design speculation."* A macro is added because a corpus branches on
   it — **[MEASURED]** FreeRTOS needs **2**, not 422.
4. **Never "fix" a failing gate by weakening it.** 🔴 **Automatic reject.** If T6 cannot render
   byte-identically, **stop and report** — do not relax the gate, and do not reproduce a bug to
   satisfy it.
5. **Never modify an ADR during implementation.** 🔴 **Automatic reject.** ADR-016 is frozen. If
   implementation proves a contradiction: **stop, document it, propose the smallest change** — do not
   edit the ADR mid-task.
6. **Verify the binary you tested.** **[FACT]** A filtered build log hid `LNK1168` and produced a
   confidently wrong conclusion from a **stale EngineCli**. Check timestamps. Read unfiltered logs.
7. **Measure; do not reason.** **[FACT]** Every wrong conclusion in this project — six of them —
   came from **reasoning where measuring was available**, or from a **search that silently failed to
   match** (the Allman grep: 6 vs 424 enums; `": error"` hiding `LNK1168`; `[regex]::Escape` +
   `-SimpleMatch`; `\b__?asm__?\b` requiring a trailing underscore). **A search that returns nothing
   is not evidence of absence until the search itself is proven.**
8. **Unknown stays unknown.** Never invent a default to make a corpus pass.

---

# PART 6 — Success criteria

ADR-016 is **successfully implemented** when **all** hold:

## Functional (measurable)

| # | Criterion | Measurement | Target |
|---|---|---|---|
| **S1** | 🔴 **FreeRTOS `BaseType_t` is 8 bytes** | T10 | **8** (currently **4**) |
| **S2** | We take GCC's `#if` branches | `__x86_64__` + `__GNUC__` rendered | **11 divergent conditionals resolved** |
| **S3** | TASKING unchanged | macro set diff | **empty, or every entry justified in writing** |
| **S4** | No regression | native suite | **3143 / 0** |
| **S5** | No regression | canary / `sccm_assignDefaultValues` | **9 / 28** |
| **S6** | Macro equivalence | vs `gcc -dM -E -` | **modelled subset matches; no unjustified extras** |
| **S7** | Cache correctness | 2 capability sets | **2 directories** |
| **S8** | FreeRTOS re-measured post-fix | T10 | 195 / 1,123 / 97.3% / 42.5% **re-confirmed or explained** |

## Architectural (reviewable)

| # | Criterion | Check |
|---|---|---|
| **S9** | No spelling outside `Profile/` | 🔎 grep → **zero hits** |
| **S10** | No hand-maintained macro list | `tasking_macros.inc` **deleted** |
| **S11** | Every fact one owner | no field duplicated with `BuildCapabilities` |
| **S12** | Derived facts immutable | no derived fact stored on a profile |
| **S13** | No host in analysis | `Profile/` does not link `Execution/` |
| **S14** | No guessed information | every emitted macro traces to a fact; unknown target ⇒ **no macro** |
| **S15** | M4 still frozen | only the seeding path touched |
| **S16** | Zero engine changes | Frontend/Semantic/Analysis/Strategy/Generation/TestModel/Coverage/Execution **untouched** |

**[OPINION] S16 is the strongest single signal.** ADR-016 claims adding a compiler needs **no engine
change**. If T1–T11 land without touching a single engine module, the abstraction held. **If they do
not, it did not** — regardless of whether the tests pass.

## Explicitly NOT success criteria

- **A GccProfile existing.** Not required. `standard-c` + a correct environment may suffice — **let
  evidence decide.**
- **All 422 GCC macros modelled.** **Explicitly rejected.**
- **Harness build rate improving.** B1/B2 are **separate defects** with separate root causes. ADR-016
  is a **prerequisite for measuring them correctly**, not a fix. **[HYPOTHESIS]** The 97.3%/42.5%
  split will survive T10 unchanged; if it moves, that is a **finding**, not a win.
- **Execution or coverage working.** Non-goals (ADR §12).

---

## Stop conditions — halt and report, do not improvise

1. **T6** cannot render TASKING byte-identically **and** a difference cannot be justified.
2. **T10**: `BaseType_t` is still 4 bytes after T7/T9.
3. Any task requires a change to an **engine module** (violates S16).
4. Any task requires **modifying ADR-016** (violates discipline rule 5).
5. Any task requires **host information in analysis** (violates INV-5).
6. Any task can only pass by **guessing** (violates INV-6).

**In every case: stop, document the contradiction, propose the smallest architectural change —
do not redesign, and do not weaken a gate.**
