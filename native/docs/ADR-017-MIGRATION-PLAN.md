# ADR-017 — Migration Plan

**Implementation guide for the compiler-driven frontend pivot.**
**No code changed by this document.** Architecture of record: `ADR-017-Compiler-Driven-Frontend.md`.

Tags: **[FACT]** · **[MEASURED]** · **[HYPOTHESIS]** · **[UNKNOWN]**.

---

## Principles (binding, from the roadmap mandate)

1. **Every milestone compiles and passes 3143/0** (re-baseline only for tests a milestone adds — see
   open item T2-3).
2. **One architectural change per milestone.** Independently reviewable.
3. **Additive before subtractive.** Nothing is DELETED until the primary path is green; the fallback
   is retained.
4. **Measure, don't assume.** Every milestone with a behavioural claim ends in a measurement, not an
   inference. (Standing lesson: "no failures reported" ≠ "correct".)
5. **Frozen things stay frozen:** M4 grammar core, the flat ABI is append-only, TASKING behaviour
   byte-identical.

---

## PART 4 — Milestones

Complexity: **S** ≤ ~1 file · **M** a few files, one module · **L** cross-module.
Each milestone: **KEEP** (untouched) is implied for everything not listed.

### M0 — Baseline & version control
- **Purpose.** Commit the current T1–T3 + BuildCapabilities state; establish the diffable baseline.
- **NEW/MODIFY/DELETE.** none (git only).
- **Files.** —
- **Risk.** none. **[FACT]** `native/` was committed to `feat/native-engine` earlier; T1–T3 and the
  caps change are **uncommitted** and must be committed before migration so every later milestone is
  attributable.
- **Rollback.** n/a.
- **Success.** clean tree; suite 3143/0; snapshot metrics recorded.

### M1 — `CompilerDriver` interface + GCC adapter (inert)
- **Purpose.** Name the compiler-invocation abstraction. Extract, don't invent.
- **NEW.** `Profile/include/profile/compiler_driver.h` (interface: `preprocess(...)`, `build(...)`),
  `…/gcc_driver.*`.
- **MODIFY.** none consuming it. **[FACT]** Body is lifted from the proven `GccDwarfBackend` spawn
  code (Windows-safe quoting, handle redirection) — not new risk.
- **Risk.** LOW. Inert; nothing calls it.
- **Rollback.** revert; nothing depends on it.
- **Success.** builds; 3143/0; a unit test runs `gcc --version` through the driver.

### M2 — `PreprocessorInvoker` (inert)
- **Purpose.** (TU + compile command) → `.i`.
- **NEW.** `PreprocessorInvoker` using `CompilerDriver`; input cache keyed on (path, flags, includes).
- **Risk.** LOW. Inert.
- **Success.** unit test: preprocess a fixture `.c`, assert the `.i` contains an expected expanded
  typedef. 3143/0.

### M3 — Lexer: recognise linemarkers
- **Purpose.** Make the lexer *tolerate and record* `# N "file" flags` (and `#line N "file"`).
- **MODIFY.** `Frontend/src/lexer.cpp` — recognise the directive, emit a position-mapping token/event;
  do **not** treat it as an error.
- **Risk.** MEDIUM. Touches frozen M4. **Mitigation:** raw source has **no** linemarkers
  (**[MEASURED]** 0 in FreeRTOS `.c`), so every existing test is unaffected by construction; add new
  linemarker tests.
- **Rollback.** revert; lexer returns to prior behaviour.
- **Success.** 3143/0 **unchanged**; new test: a linemarker is recognised and its file/line captured.

### M4 — `SourceMapper` (standalone)
- **Purpose.** `.i` position ⇄ original `file:line`, from the recorded linemarkers.
- **NEW.** `SourceMapper` consuming the M3 events.
- **Risk.** LOW-MEDIUM. Standalone; correctness is the whole point → heavy unit tests.
- **Success.** unit test: given a `.i` with nested `#include` linemarkers, round-trip several
  positions to the correct original file+line. 3143/0.

### M5 — `TranslationUnitProvider` seam (pure refactor)
- **Purpose.** Introduce the interface; wrap the **current** path as `RenderedProvider` with
  **zero behaviour change**.
- **NEW.** `TranslationUnitProvider` interface; `RenderedProvider` (moves today's
  `engine_facade` preprocess+parse into it).
- **MODIFY.** `engine_facade` calls the provider instead of inline preprocessing.
- **Risk.** MEDIUM. Refactor of the live path. **Mitigation:** behaviour-preserving; the suite is the
  guard.
- **Rollback.** revert to inline path.
- **Success.** 3143/0 **byte-identical**; analyze output unchanged on FreeRTOS + SAS_ECU.

### M6 — `CompilerPreprocessedProvider` (behind a flag)
- **Purpose.** The primary path exists but is **not default**.
- **NEW.** `CompilerPreprocessedProvider` = BuildCapture(min) → PreprocessorInvoker → parser →
  SourceMapper attached.
- **MODIFY.** EngineCli: `analyze --preprocessed` selects it.
- **Risk.** MEDIUM. First real use of the `.i` path end-to-end.
- **Rollback.** flag off → RenderedProvider.
- **Success. [MEASURED] THE FIRST MILESTONE (A1+A2):** on FreeRTOS,
  `analyze --preprocessed` yields ≥ current function counts, **0 parse failures**, and
  **`BaseType_t == 8 bytes`**. Plus a **correctness spot-check** (symbols resolve; a known
  `file:line` maps correctly) — not merely "no crash".

### M7 — `BuildCapture`: `compile_commands.json` + synthesiser
- **Purpose.** Real per-TU compile commands; replace include-dir guessing.
- **NEW.** `BuildCapture` with a `compile_commands.json` reader **and** a directory-scan synthesiser
  (**[MEASURED]** corpus has no `compile_commands.json`).
- **MODIFY.** `CompilerPreprocessedProvider` consumes BuildCapture instead of a hard-coded include set.
- **Risk.** MEDIUM.
- **Success.** analyze on the corpus via captured commands = M6 result; 3143/0.

### M8 — Make compiler-driven the DEFAULT when a compiler is available
- **Purpose.** Flip the primary path; rendering becomes explicit fallback.
- **MODIFY.** provider selection: compiler present → CompilerPreprocessedProvider; absent →
  RenderedProvider (logged as degraded).
- **Risk.** MEDIUM-HIGH (default behaviour change). **Mitigation:** fallback regression must stay green.
- **Rollback.** revert selection default.
- **Success. [MEASURED]** default analyze on FreeRTOS uses the `.i`; `BaseType_t==8`; **fallback
  path (compiler forced absent) reproduces pre-migration `standard-c` behaviour** (A8).

### M9 — Coverage + Reporting through SourceMapper
- **Purpose.** Positions in **original** source (A4, A7).
- **MODIFY.** M13 Coverage and M16 Reporting to resolve locations via SourceMapper.
- **Risk.** MEDIUM.
- **Success.** a coverage result on a corpus function reports **original** `file:line`; traceability
  matrix locations correct.

### M10 — Fix build blockers B1, B2 (orthogonal, but required for A5–A7)
- **Purpose.** Harness actually builds → execution → coverage reachable.
- **MODIFY.** B1 in `TestModel/builder.cpp` (do not emit unknown-signature stubs); B2 in
  `TestModel/renderer.cpp` (declare locals without top-level `const`). **One at a time** (B1 first —
  **[MEASURED]** 106 harnesses green from B1 alone vs 5 from B2).
- **Risk.** MEDIUM. Independent of the frontend pivot; sequenced here because A5+ need them.
- **Success. [MEASURED]** harness build 0/186 → target 186/186; then execute; then coverage.

### M11 — Demote rendering to documented fallback; retire T4–T9 plans
- **Purpose.** Close the migration.
- **MODIFY.** docs/comments mark `predefined_macros()` / `standard_headers.cpp` FALLBACK-ONLY.
  **DELETE nothing** that the fallback still needs.
- **Risk.** LOW.
- **Success.** all ADR-017 acceptance criteria A1–A9 met.

---

## PART 6 — Technical risks

### Measured (facts)
| ID | Risk | Evidence | Handling |
|---|---|---|---|
| **R1** | Parser must handle system-header dialect (`__attribute__` ×1092, `__extension__`, `__restrict`, `__inline`, `__builtin_*`) | **[MEASURED]** parser survived the heavy `.i` (107 fns) | Incremental hardening (M6/M measured gaps); not a blocker, a backlog |
| **R2** | Lexer has **no linemarker handling** | **[MEASURED]** grep empty; yet `.i` parsed (tolerated, not mapped) | M3 adds recognition; M4 adds mapping |
| **R3** | Corpus ships **no `compile_commands.json`** | **[MEASURED]** find empty | M7 synthesiser (directory scan, as today) |
| **R4** | `.i` is larger, and its line numbers are `.i`-relative | **[MEASURED]** +20%–3× size; 357 linemarkers/`queue.i` | SourceMapper (M4); positions never surfaced raw |

### Hypotheses (believed, unverified — must be measured before relying on)
| ID | Hypothesis | Why | When measured |
|---|---|---|---|
| **R5** | The 42/107-function parses are **correct**, not merely non-crashing | plausible but **unproven**; attributes may be silently skipped | M6 correctness spot-check |
| **R6** | TASKING/IAR/GHS `.i` parse similarly | structurally they emit C+dialect | when a non-GCC `.i` is available |
| **R7** | M3 layout has **no remaining hard consumer** once the compiler builds the harness | the compiler does harness layout | audit consumers before any M3 DELETE |
| **R8** | B1/B2 fully unblock the build | measured *counts*, not a green build | M10 |

### Unknowns (no evidence either way)
| ID | Unknown |
|---|---|
| **R9** | Linemarker **format variance** across TASKING (`ctc`) / IAR / GHS — dialect-specific parsing in SourceMapper. **[UNKNOWN]** — `ctc` licence-gated, cannot inspect. |
| **R10** | Windows vs Linux compiler-invocation differences beyond GCC (path/quoting/temp handling). GCC path is proven on Windows; others unmeasured. |
| **R11** | Whether some customer system headers use constructs our parser genuinely rejects (vs skips). Localised, honest failures — but volume unknown until a large real corpus is run. |
| **R12** | Post-preprocessing, does the CUT-source embedding in the renderer (`.i` slice vs original) interact badly with B1/B2 harness build? Unmeasured. |

**[OPINION]** The migration is **de-risked where it matters most** (R1–R4 measured; the catastrophic
"parser rejects `.i`" mode disproven) and **honest where it is not** (R5–R12 flagged, not hand-waved).
No milestone depends on an unverified hypothesis without a measurement gate.

---

## Dependency order (one line)

```
M0 ─► M1 ─► M2 ─► M3 ─► M4 ─► M5 ─► M6* ─► M7 ─► M8 ─► M9 ─► M10(B1►B2) ─► M11
                                    └ first milestone: parser on .i, BaseType_t=8
```

`*M6` is the point of no return for correctness confidence: it must pass the **spot-check**, not just
compile. Everything before M6 is inert or behaviour-preserving and cheaply reversible.

## Open items inherited (decide before the milestones they touch)
- **T2-3** — the "3143/0 unchanged" vs "add unit tests" contradiction. Re-baseline to `3143+N` so
  M1–M6 can ship their tests. **Needed before M1.**
- **T1-1** — code (`VX-toolset`) vs KB (`SmartCode/10.2r1`) product/version divergence. Metadata only
  now; decide authority before any reporting relies on it.
