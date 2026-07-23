# ADR-017 — Compiler-Driven Frontend

**Status: ACCEPTED (2026-07-16). Primary architecture.**
**Supersedes** the rendering-based preprocessing direction of ADR-016 (see §Part 5).
**No code changed by this document.** This is the architecture of record; the migration is in
`ADR-017-MIGRATION-PLAN.md`.

Tags: **[FACT]** observable now · **[MEASURED]** produced by a run · **[HYPOTHESIS]** unverified ·
**[OPINION]** judgement.

---

## Decision

**The customer's real compiler becomes the source of truth for everything up to and including
preprocessing. CanDoIt owns everything after.**

The compiler is invoked in preprocess-only mode (`-E` / equivalent) to produce a preprocessed
translation unit (`.i`); our parser consumes the `.i` instead of raw source. The engine no longer
emulates preprocessing for compilers it can invoke.

## Why (evidence, not reasoning)

**[MEASURED]** All decisive facts were measured this session:

1. Our **existing parser already consumes real `gcc -E` output** with no modification:
   `queue.i` → 42 functions / 62 structs / 60 typedefs; a `<stdio.h>+<stdlib.h>+<string.h>+<math.h>`
   unit → 107 functions / 27 structs. No crash in either.
2. The `.i` carries `typedef long long BaseType_t` — **the correct 8-byte width** — because the
   compiler evaluated `#if defined(__x86_64__)`. **The M20 bug class is structurally eliminated**, not
   patched.
3. `gcc -E` injects **414–1,092 `__attribute__`, 46 `__extension__`, 51 `__restrict`, 357
   linemarkers** from expanded system headers. The parser survived all of it.

**[OPINION]** The correctness gain is categorical: rendering can only ever *approximate* the compiler
(422 macros, `#if` evaluation, include ordering — one silent miss = analysing a different program).
Compiler-driven preprocessing analyses the compiler's own output *by construction*. For the
certification market (ISO 26262 / IEC 61508 / DO-178C) this converts a *tool-qualification liability*
("we must qualify our preprocessor emulation, and can never fully prove equivalence") into a
*representativeness argument* ("preprocessing was done by the same compiler that builds the shipped
binary").

---

## PART 1 — Final architecture

### Responsibility boundary

```
                         ┌─────────────────────── THE COMPILER OWNS ───────────────────────┐
  Project (sources,      │  preprocessing · #include resolution · predefined macros ·       │
  build system) ───────► │  conditional compilation (#if) · standard headers · macro        │
                         │  expansion (incl. function-like) · dialect header content        │
                         └───────────────────────────────┬─────────────────────────────────┘
                                                          │ produces
                                                          ▼
                                       Preprocessed Translation Unit (.i)
                                       + linemarkers ( # N "orig.c" )
                                                          │
                         ┌────────────────────────── CANDOIT OWNS ─────────────────────────┐
                         │                                ▼                                  │
                         │   Parser ──► AST ──► Semantic ──► Program Analysis                │
                         │      │                                   │                        │
                         │   SourceMapper (.i line ⇄ orig file:line, from linemarkers)      │
                         │                                          ▼                        │
                         │   Test Strategy ──► Harness Generation ──► Test Model             │
                         │                                          │                        │
                         └──────────────────────────────────────────┼───────────────────────┘
                                                                    ▼
                                       Generated harness (C) ──► THE COMPILER (build)
                                                                    │
                         ┌──────────────────────────────────────────┼───────────────────────┐
                         │   Execution ──► Coverage ──► Reporting  (CanDoIt owns)            │
                         └──────────────────────────────────────────────────────────────────┘
```

### What the compiler owns
Preprocessing, include resolution, predefined macros, conditional compilation, standard headers,
macro expansion, and the *building* of the generated harness. **CanDoIt never re-implements any of
these for a compiler it can invoke.**

### What CanDoIt owns
Parsing the `.i`, the AST, semantic analysis / symbol resolution, CFG / dataflow / program analysis,
test strategy, oracle classification, harness generation, execution orchestration, coverage
instrumentation and collection, reporting, and **source mapping** (the seam that keeps every position
expressed in original `file:line` despite parsing the `.i`).

### The seam
A single new interface — **`TranslationUnitProvider`** — separates "how a TU becomes tokens/AST" from
everything downstream. Two implementations:
- **`CompilerPreprocessedProvider`** (PRIMARY) — invoke the compiler `-E`, parse the `.i`.
- **`RenderedProvider`** (FALLBACK) — the current path (our preprocessor + rendered macros +
  generated headers), for **compiler-absent, analysis-only** operation.

**[OPINION]** The fallback is a documented *degraded mode*, not a co-equal path. It exists so the
product still parses + strategises when no compiler is wired up; it does not build or run.

---

## PART 2 — Module classification

| Module | Verdict | Why |
|---|---|---|
| **M0 Core** (arena, diagnostics, versions) | **KEEP** | Foundational; unaffected. |
| **M1 CompilerProfile** | **SHRINK** | Loses macro rendering, predefined macros, generated headers. Retains: (a) how to invoke the compiler for `-E`/build, (b) **parser dialect vocabulary** (attributes/keywords/intrinsics — still needed, the `.i` contains them), (c) **ABI/layout facts** for M3. |
| **M1: `predefined_macros()` / macro rendering** | **FALLBACK ONLY** | Used only by `RenderedProvider`. |
| **M1: generated `stdint/stddef/stdbool`** (`standard_headers.cpp`) | **FALLBACK ONLY** | The `.i` inlines the real ones. Kept for compiler-absent mode. |
| **M1: `CompilerIdentity` / `TargetArchitecture` / `LanguageDialect`** (ADR-016 T1–T3) | **KEEP as metadata; rendering role DELETED** | The *facts* retain thin value (reporting, backend routing, M3 layout-strategy selection). Their macro-rendering *purpose* (T4–T9) is cancelled — **and was never built**. |
| **M1: `BuildCapabilities` language/arch fields** | **KEEP (small) / FALLBACK** | Populated by BuildCapture; feed the fallback resolvers. |
| **M3 Layout / ABI** | **KEEP — role shrinks; VERIFY consumers** | The real compiler lays out the built harness. M3's computed offsets may have **no remaining hard consumer**; this MUST be verified during migration (Risk R7). The `GccDwarfBackend` invocation machinery is the **template** for CompilerDriver. |
| **M4 Frontend — Preprocessor** | **MODIFY → `.i`-tolerant** | On the primary path it becomes a near-no-op that **tolerates linemarkers** rather than expanding macros. Its full engine survives for the fallback. |
| **M4 Frontend — Lexer** | **MODIFY** | Add linemarker (`# N "file" flags`) recognition. **[FACT]** Currently none. |
| **M4 Frontend — Parser** | **MODIFY (harden)** | Robustness against system-header dialect (`__attribute__`, `__extension__`, `__restrict`, `__inline`, `__builtin_*`). **[MEASURED]** already survives 1,092 attributes; hardening is incremental, driven by measured gaps. **FROZEN grammar core stays frozen.** |
| **M5 Semantic** | **KEEP** | Consumes the AST; source-agnostic. |
| **M6 Program Analysis** | **KEEP** | Consumes the semantic model. |
| **M7 Harness Generation** | **KEEP** | B1/B2 build blockers are orthogonal to preprocessing. |
| **M8 Test Strategy** | **KEEP** | |
| **M9 Test Generation** | **KEEP** | |
| **M10 Test Model** | **KEEP** | B1 stub-signature fix lands here (`builder.cpp`), independent of this ADR. |
| **M11 Oracle** | **KEEP** | |
| **M13 Coverage** | **MODIFY** | Instrumentation is line-based; results must be expressed in original source via **SourceMapper**. |
| **M14 Expansion / M15 Selection** | **KEEP** | Model-level; source-agnostic. |
| **M16 Reporting** | **MODIFY** | Diagnostics/traceability locations must map through SourceMapper to original `file:line`. |
| **M17 Execution Platform** | **MODIFY** | Already invokes compilers; gains a **preprocess step** before analysis and reuses CompilerDriver. |
| **Engine (flat C ABI)** | **MODIFY (additive)** | New entry points for build-capture + provider selection. ABI stays append-only. |
| **EngineCli** | **MODIFY** | Add compiler-driven analyze path (measurement harness). |

---

## PART 3 — New modules

| Module | Owns | Notes |
|---|---|---|
| **BuildCapture** | Reading the *build system* — `compile_commands.json`, Make, TASKING/IAR project files — into a neutral **per-TU compile command** (compiler id, flags, include dirs, defines). | Per **build-system**, not per-compiler. **[MEASURED]** the corpus ships no `compile_commands.json`, so a **synthesiser** (from a directory scan, as today) is a required first adapter. Replaces today's include-dir guessing. |
| **CompilerDriver** | The neutral abstraction over *invoking a compiler*: preprocess-only and build modes, exit/diagnostic capture, path quoting. Per-compiler adapters (GCC first). | **Generalisation of the existing `GccDwarfBackend` invocation code** — that code already spawns a compiler safely on Windows. Not new risk; extracted and named. |
| **PreprocessorInvoker** | Turning (TU + compile command) into a `.i` via CompilerDriver, with caching keyed on inputs. | Thin; owns the `.i` artifact lifecycle. |
| **SourceMapper** | Parsing linemarkers in a `.i` and answering "`.i` position ⇄ original `file:line`" both directions. Per-compiler linemarker dialects. | **The correctness keystone.** Every downstream position (diagnostics, coverage, traceability) flows through it. |
| **TranslationUnitProvider** | The seam: given a project + TU, return tokens/AST. Impls: `CompilerPreprocessedProvider` (primary), `RenderedProvider` (fallback wrapping today's path). | Lets the whole pipeline switch preprocessing strategy behind one interface, with zero change downstream of the parser. |

---

## PART 5 — ADR disposition (identify only; do not edit)

| ADR | Status under ADR-017 | Reason |
|---|---|---|
| **ADR-001** (neutral BuildCapabilities; no raw flags) | **UNCHANGED** | Still holds; BuildCapture produces neutral commands. |
| **ADR-002** (CompilerProfile = single door for compiler knowledge) | **MODIFIED** | Still the door, but the *door is smaller*: preprocessing knowledge moves to the compiler. Profile keeps invocation + dialect vocab + ABI. |
| **ADR-013** (Confidence on every fact) | **UNCHANGED** | Applies to ABI/dialect facts still owned. |
| **ADR-015** (`resolve_abi(caps)` derives, not stores) | **UNCHANGED** | ABI derivation still valid and still used (fallback + M3). |
| **ADR-016** (Compiler Environment Architecture) | **SUPERSEDED as primary; RETAINED as fallback spec** | Its *rendering* purpose (macros, generated headers, T4–T9) is demoted to the compiler-absent path. Its *value objects* (Identity/Arch/Dialect, T1–T3) survive as metadata. **ADR-016 is not deleted** — it is the specification of the fallback. |
| **Host Compatibility Architecture** (frozen, unimplemented) | **UNCHANGED / still deferred** | Orthogonal; concerns building the harness on the host, not preprocessing. |

**[OPINION]** ADR-016 was not wasted: the T1–T3 value objects remain, and the review series produced
the evidence (`BaseType_t`, the `.i` parse) that justified this pivot. The work that ADR-017 cancels
is **T4–T9, which were never implemented.** The pivot is a saving, not a loss.

---

## PART 7 — Acceptance criteria (migration "done")

The migration is **complete** when **all** hold, each **[MEASURED]**:

| # | Criterion | Gate |
|---|---|---|
| **A1** | Parser consumes the compiler-produced `.i` for the whole FreeRTOS corpus | 9/9 TUs, function counts ≥ current, **0 parse failures** |
| **A2** | `BaseType_t` (and every `__x86_64__`-dependent type) has the **compiler's** width | `BaseType_t == 8 bytes` |
| **A3** | GCC path uses **no macro rendering and no generated headers** | `CompilerPreprocessedProvider` active; `profile_include_dir`/`predefined_macros()` not on the path |
| **A4** | Every diagnostic and analysis position maps to **original** `file:line` | SourceMapper round-trips on a linemarker-bearing `.i` |
| **A5** | Generated harness **builds** with the real compiler | (requires B1/B2 — orthogonal) 186/186 |
| **A6** | Tests **execute** | host run green on corpus |
| **A7** | **Coverage** collected and expressed in original source | statement/branch mapped through SourceMapper |
| **A8** | Rendering path still works as an explicit **fallback** (compiler-absent analysis) | fallback regression: current `standard-c` behaviour intact |
| **A9** | Native suite unchanged throughout | **3143/0** (re-baseline only for added tests, per the open T2-3 item) |

**First milestone remains A1+A2** (parser on `.i`, correct widths), **not** coverage. Coverage is last.
