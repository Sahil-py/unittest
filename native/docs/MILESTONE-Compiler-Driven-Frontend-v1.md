# Milestone Report — Compiler-Driven Frontend v1

**Status:** COMPLETE and FROZEN
**Scope:** the front half of the CAN Do It pipeline — from the real compiler's
preprocessed output through to a compilable unit-test harness.
**Baseline commits:** `d9963e7` (M6.5) → `573d23c` (M10) → `6a2e500` (P1).

This is a baseline document. It records what was built, how it was validated,
what remains, and the freeze contract. No code changes accompany it.

---

## 1. Final architecture

The compiler owns preprocessing; CAN Do It owns everything after it.

```
   Compiler  (the project's real toolchain: gcc, tricore-gcc, ...)
      │
      │  -E            invoked via CompilerDriver / PreprocessorInvoker
      ▼
    .i file            fully preprocessed translation unit + GNU linemarkers
      │
      ▼
    Parser             consumes .i directly; builds the AST
      │                (LineMarker capture + SourceMapper map .i offsets → original file/line)
      ▼
    Semantic           symbols, scopes, type/typedef/tag resolution
      │
      ▼
    Analysis           call graph, CFG, global R/W, externals,
      │                Declaration Attribution (UserProgram vs Toolchain)
      ▼
    Strategy           test plans: what to test, boundaries, oracle class
      │
      ▼
    Generation         stubs, driver, declarator printing (format_decl)
      │
      ▼
    Harness Build      the real compiler compiles the generated harness
```

Key seam: `ITranslationUnitProvider`. The primary implementation
(`CompilerPreprocessedProvider`) runs the compiler's `-E` and feeds the `.i`
to the parser; the fallback (`RenderedProvider`) uses the in-house
preprocessor. Selection is by the `CDI_HOST_GCC` environment variable —
present → compiler path, absent → rendered path. Nothing is hard-coded to a
machine or toolchain.

---

## 2. Milestones completed

| ID | Name | What it delivered |
|----|------|-------------------|
| **M1** | CompilerDriver | Value objects (CompilerIdentity, TargetArchitecture, LanguageDialect) + the driver that locates and characterises the project's real compiler. |
| **M2** | PreprocessorInvoker | Runs `<compiler> -E` on a translation unit, producing a `.i` with linemarkers; structured launch/error handling, never fabricates output. |
| **M3** | LineMarker capture | Recognises GNU `# N "file" flags` and ISO `#line` markers in the `.i` and records each with its byte offset (`physical_offset`) — the lexer sets `span.start_line = 0`, so offset, not line, is the anchor. |
| **M4** | SourceMapper | Maps a `.i` byte offset back to `{original file, line}` via binary search over the captured markers + the SourceManager. Restores true provenance lost during preprocessing. |
| **M5** | TranslationUnitProvider | The `ITranslationUnitProvider` seam and `TranslationUnit` (tokens + status + a `shared_ptr<Preprocessor>` backing that keeps token-text views alive). |
| **M6** | CompilerPreprocessedProvider | The engine consumes real compiler `.i` output as the primary path; proven the existing parser accepts it unchanged (BaseType_t width correct, per-CUT parity with the rendered path). |
| **M6.5** | Declaration Attribution | Each declaration attributed to its origin file (SourceMapper) and classified UserProgram vs Toolchain; Toolchain declarations are dropped so the program model is only the user's program. Replaces the old name-based origin heuristic. |
| **P1** | Function-pointer declarator correctness | Parser now binds the `*` in a parenthesised declarator correctly: `T (*p)(void)` is pointer-to-function, not function-returning-`T*`. First (and only exercised) type-construction defect, now fixed exactly. |

Supporting harness-build work landed alongside M6.5 (B1 stub/StdLib linking,
B2 const parameters, B3 undeterminable stub signatures, B4a extern-global
declaration printing) and the M10 declarator-printer change that routes every
parameter local through `format_decl`.

---

## 3. Final validation

All figures measured on this baseline (commits above), FreeRTOS/MinGW corpus
(9 translation units) with MinGW GCC 16.1.0.

| Check | Result |
|-------|--------|
| **Native suite** | 3184 passed, 0 failed, exit 0 |
| **Harness compile** | **186 / 186** CUT harnesses compile clean (`gcc -fsyntax-only`), up from 185/186 pre-P1 |
| **Compiler-driven path** (`CDI_HOST_GCC` set) | primary path; parser consumes `.i`; 186/186 |
| **Rendered path** (`CDI_HOST_GCC` unset) | fallback path exercised by the native suite; no regression |
| **Per-CUT parity** | compiler-driven and rendered paths produce byte-identical harnesses for the sampled CUTs (and identical wrong output before P1, which located the defect in the shared parser) |
| **Parser regression** | declarator/parser tests pass, including the strengthened `int (*fp)(int, char *)` vs `int *gp(void)` assertions |

---

## 4. Final known limitations (measured only)

Only limitations observed in code and cross-checked against the corpus are
listed. None speculative. Verified absent from the corpus: `_Alignas`,
`[static N]`/qualified array parameters, `_Generic`, K&R definitions.

| # | Limitation | In corpus? | Affects correctness? | Priority |
|---|-----------|-----------|---------------------|----------|
| 1 | **K&R function definitions lose parameter types** (`parser.cpp` fn-def path skips the K&R declaration list). | No | Yes — for K&R only; params become untyped | Can defer |
| 2 | **`_Alignas(...)` discarded** (consumed, alignment not modeled). | No | No — alignment doesn't change call-type fidelity | Can defer |
| 3 | **Array-bracket qualifiers/`static` dropped** (`int a[static 10]`); size expression kept. | No | No — array parameters decay to pointers | Cosmetic |
| 4 | **VLAs modeled as ordinary arrays**; `array_size` is an unevaluated `Expr*` (`[]` → null size, correct). | No (true VLA); `[]` yes and correct | No | Can defer |
| 5 | **Implicit-typedef recovery** guesses an unknown identifier is a type when a header is missing (flagged `implicit`). | No — `gcc -E` supplies all headers on the primary path, so it never fires | No on primary path | Can defer |
| 6 | **Attributes stored as an opaque `Attr` channel**, not semantically modeled (by design). | Yes (`__attribute__` present) | No for driving — `packed` changes layout but the harness drives fields by name | Can defer (by design) |
| 7 | **Printer fallbacks** in `leaf_spelling` (anonymous tag → `cdi_anon`, empty/unknown → `int`). | No | Potentially — for an anonymous-struct-typed parameter | Can defer |

**Must fix before execution: none.** No exercised, correctness-affecting
type-construction approximation remains. The 186/186 clean compile is the
empirical backstop.

---

## 5. Lessons learned — architectural decisions that proved correct

- **The compiler owns preprocessing.** Delegating `-E` to the project's real
  toolchain eliminated an entire class of divergence (macro definitions, target
  widths, conditional compilation). The engine analysed the *same* program the
  compiler compiles — the earlier `__x86_64__`/`__GNUC__`-absent BaseType_t-width
  bug simply cannot recur.

- **The parser consumes `.i` unchanged.** We proved the existing parser accepts
  real preprocessed output as-is. The migration required no parser rewrite —
  only a new provider and the linemarker/SourceMapper provenance channel. The
  parser stayed compiler-independent; toolchain specifics enter as data.

- **Declaration Attribution belongs in Analysis, by source file.** Attributing
  each declaration to its origin file and dropping Toolchain declarations
  removed the over-inclusion noise (the bulk of externals/globals) *without*
  name heuristics or compiler-specific rules. Ownership is computed once, from
  provenance, not guessed from names.

- **The renderer must faithfully print the AST — nothing more.** The final
  blocker taught this the hard way: string-concatenation in the renderer was
  masking a parser type-construction bug. Making the renderer a faithful printer
  (`format_decl` everywhere) surfaced the real defect at its true stage (the
  parser), where it was fixed. A printer that "corrects" the model hides bugs;
  a printer that faithfully prints the model exposes them.

- **Analysis owns declaration ownership; downstream consumes it.** Strategy,
  Generation, and TestModel never re-derive what is user code vs toolchain code —
  they read the attributed model. One authority, computed once.

---

## 6. Freeze declaration

**Frontend v1 is frozen.**

Frozen components: CompilerDriver, PreprocessorInvoker, LineMarker capture,
SourceMapper, TranslationUnitProvider, CompilerPreprocessedProvider,
Declaration Attribution, and the parser's declarator/type construction.

- **Future parser work requires a measured correctness defect from a real
  corpus.** No change without a reproduced failure on real source.
- **New language features are not added proactively.** Grammar is extended only
  when a corpus exercises a construct and the current handling is measurably
  wrong.
- The renderer remains a faithful printer of the AST; it does not compensate for
  model gaps.

Any change to a frozen component is a new, separately-justified work item, not a
continuation of v1.

---

## Phase 2 roadmap (proposal — ranked strictly by dependency)

Phase 2 begins only after this baseline is formally frozen. Each item depends on
the ones above it.

1. **Execution** — run the 186 compiled harnesses on the host backend and
   capture actual results. Depends only on: frozen Frontend v1 + the existing
   harness build. This is the immediate next step; nothing else can be validated
   without real execution results.

2. **Oracle / Verification wiring on the GCC corpus** — record golden results
   from Execution, then replay/verify and flag regressions. Depends on:
   Execution (needs real actuals to record).

3. **Coverage** — instrument the CUT and measure statement/branch/decision
   coverage from real runs. Depends on: Execution (coverage is meaningless
   without runs).

4. **Intelligent test expansion on the GCC corpus** — close measured coverage
   gaps iteratively. Depends on: Coverage (needs a gap signal) + Oracle (needs
   pass/fail).

5. **Selection / minimization on the GCC corpus** — reduce the suite while
   preserving coverage, requirements, and regression capability. Depends on:
   Expansion + Coverage + Oracle (minimization is verification-aware).

6. **Certification / reporting for the GCC corpus** — traceability matrix and
   certification report from real execution + coverage evidence. Depends on: all
   of the above (it is a pure consumer of their results).

7. **Second backend bring-up (target/sim)** — run the SAME harnesses on a
   non-host backend via the execution platform's capability selection. Depends
   on: Execution (the contract and host proof must exist first); independent of
   3–6.

**Critical path:** Execution → Oracle → Coverage → Expansion → Selection →
Certification. Backend bring-up (7) branches off Execution and can proceed in
parallel once the execution contract is exercised on the GCC corpus.

No implementation performed. Report and freeze only.
