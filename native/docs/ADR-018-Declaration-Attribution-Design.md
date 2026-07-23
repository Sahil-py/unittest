# ADR-018 — Declaration Attribution (M6.5) — Design

**Design only. No code changed.** Proposes a milestone that makes each declaration carry its
origin, so compiler/system-header declarations never enter the user program model.

Driven by the measured finding (B4b impact study): **4 of 5 compile blockers (B1, B3, B4a-volume,
B4b) are system/compiler-header origin; ~88% of externals and ~92% of globals in the
compiler-driven path are inlined-header noise.** One mechanism removes the class.

Tags: **[FACT]** · **[MEASURED]** · **[OPINION]**.

---

## First principle (restated)

A compiler `.i` is **not** the user's program. It is
`user source + project headers + compiler runtime + intrinsic headers + system headers`.
Only the user's program (user source + project headers) should feed Analysis, stub generation and
global generation.

---

## Current pipeline — what enters, where origin is lost

| Stage | Declarations entering | Origin information | Verdict |
|---|---|---|---|
| **Parser (M4)** | every declaration in the `.i` (all inlined headers) | **[FACT]** `Decl::span` carries `{FileId, byte_start}` — a reliable `.i` byte offset | origin **present** (as offset) |
| **Semantic (M5)** | the same, as `Symbol` | `Symbol::decl->span` — same offset | origin **present** |
| **Analysis (M6)** | builds `External`/`GlobalInfo` from `Symbol` | **[FACT] classifies `External::origin` by `classify_origin(NAME)` — a name heuristic — and never reads `sym->decl->span`** | **⛔ ORIGIN LOST HERE** |
| **Builder (M10)** | `prog_.externals`, `prog_.globals` | only name + type strings; no origin | origin **absent** |
| **Renderer (M10)** | `stub_sigs`, `extern_globals` | none | origin **absent** |

**[FACT] The loss point is Analysis.** The span (hence the origin file) is reachable at that stage
via `External.sym->decl->span.byte_start`, but Analysis throws it away and guesses origin from the
symbol name. That name guess is exactly what B1/B3 had to special-case.

---

## Source attribution — is it possible today?

**[FACT] Yes, with zero new frontend data.** The chain already exists:

```
External.sym  ->  Symbol::decl  ->  Decl::span.byte_start   (offset in the .i)
                                          |
                             SourceMapper::map(offset)        (M4, built from M3 linemarkers)
                                          |
                                   original file path         (e.g. .../mingw64/include/string.h
                                                                     vs  .../corpus/src/queue.c)
```

**[MEASURED]** Confirmed on the corpus: memcpy → `string.h`, `_XcptActTab` → `excpt.h`,
`__bf16` → `avx512bf16vlintrin.h`, the const param → `list.c`. The byte offset is reliable (the M4
line-number limitation does not apply — SourceMapper works in offsets).

**Missing information: none for the mechanism.** The one thing Analysis lacks is *access* to a
`SourceMapper` (it is not currently passed one) and a rule to classify an origin **path** as
project vs toolchain.

**Earliest point origin can become part of the declaration model:** the moment `External`/
`GlobalInfo` are created in Analysis (`add_ext` / the globals loop). That is where the `Symbol` and
its span first meet the program model.

---

## Design answers

### 1. SourceMapper as a service, or Origin on every declaration? — **Both, layered.**

- **SourceMapper stays the per-TU MECHANISM** (offset → file). Built once per translation unit.
- **Each program-model declaration carries a derived `Origin`** (the classified result), computed
  once in Analysis and stored. Downstream consumers (builder, reporting) read the stored `Origin`
  and never re-map. **[OPINION]** Re-mapping in every consumer would scatter SourceMapper across
  modules; computing once at the loss point and storing is both cheaper and single-owner.

### 2. What must `Origin` contain? — **Minimum: the file + a project/toolchain verdict.**

The only decision the pipeline needs is *"is this part of the user's program?"* — which drives
stubbing, global storage, and (later) which functions are testable. The minimum:

```
struct Origin {
    std::string_view file;     // original declaring file (for reporting/traceability)
    enum class Kind : uint8_t { UserProgram, Toolchain, Unknown } kind;
};
```

- **`UserProgram`** = user source + project headers (files under the project's own dirs).
- **`Toolchain`** = compiler/system headers (files under the compiler's include tree).
- **`Unknown`** = no linemarker governs it (rare; treated conservatively — see migration).

**[OPINION] The finer categories the task listed** (SDK header vs compiler-runtime vs intrinsic vs
generated) **are NOT required for the filter** — `UserProgram | Toolchain` is sufficient to remove
100% of the measured noise. Keep them out of the minimum; add them later only if reporting demands
it. Carrying `file` covers reporting for now.

**Classification rule (the only new judgement):** a path under the project's include/source dirs →
`UserProgram`; a path under the compiler's include dirs → `Toolchain`. The project dirs are the
user's `-I` set (already known); the compiler's include roots are derivable from the compiler
(`gcc -print-search-dirs` / `-print-file-name`), owned by the provider that ran `-E`.

### 3. Who owns "this declaration belongs to the user's program"? — **Analysis (M6). Exactly one.**

**[OPINION]** Analysis is the single place that constructs the program model, and it is where origin
is currently lost. Attribution is a *program-model fact*, not a rendering concern, so it belongs
upstream of the builder. This **replaces the name-based `classify_origin`** with file-based
attribution — which also retires the "no name heuristics" tension from B3.

### 4. Which tactical fixes become redundant?

| Fix | After attribution | Why |
|---|---|---|
| **B1** (skip StdLib stubs by name) | ✅ **Fully redundant** | memcpy is `Toolchain` (string.h) → never a user external. The name-set heuristic is subsumed by file origin. |
| **B3** (skip unknown-signature stubs) | ◑ **Mostly redundant, keep as guard** | `_mm256_*` is `Toolchain` (immintrin) → excluded. But B3 still protects against a genuinely-unparseable *user* external, so keep it as defense-in-depth. |
| **B4b** (proposed `__bf16` mitigation) | ✅ **Never needs implementing** | `__bf16`'s phantom global is `Toolchain` (avx512bf16vlintrin.h) → excluded before it reaches the builder. |
| **B4a** (format_decl for extern globals) | ❌ **Stays** | A correctness fix for *user* array/fn-ptr globals (list.c may have them). Attribution reduces volume, not the need. |
| **B2** (strip top-level const) | ❌ **Stays** | User-origin rendering fix; unrelated to attribution. |

**[OPINION] Net: attribution subsumes B1, obviates B4b, and largely absorbs B3 — three of the four
symptom fixes — while the two genuine user-code fixes (B2, B4a) remain.**

### 5. Can it be introduced without touching Parser, Semantic or Strategy? — **Yes. The seam:**

```
Provider (M5/M6)            Analysis (M6)                     Builder (M10)
────────────────            ─────────────                     ─────────────
TranslationUnit already      receives the SourceMapper,        reads External.origin.kind;
has pp (linemarkers) +       maps sym->decl->span.byte_start    emits stubs / extern-globals
the .i FileId  ──build──►    -> Origin, stores it on            ONLY for UserProgram (or
SourceMapper, attach to      External / GlobalInfo              Analysis pre-filters and the
the TranslationUnit                                             builder is untouched)
```

- **Parser / Semantic:** unchanged — they already emit `span`.
- **Strategy:** unchanged — it consumes plans, not declaration origins.
- **Touched:** `TranslationUnit` (carry a `SourceMapper`), **Analysis** (attribute + store `Origin`),
  and *either* Analysis (pre-filter the model) *or* the builder (filter on `Origin`). Engine facade
  wires the SourceMapper from provider to analyzer.

**[OPINION]** Preferred: **Analysis both attributes AND filters** (drops `Toolchain` externals/globals
from the model), so the builder, renderer, reporting and every future consumer see a clean model with
no per-consumer filtering. Single owner, single filter point.

---

## Output

### 1. Recommended pipeline

```
Provider ──► TranslationUnit{ tokens, .i FileId, SourceMapper }
                 │
             Parser ─► Semantic ─► Analysis
                                     │  for each External/GlobalInfo:
                                     │    origin = classify(SourceMapper.map(sym->decl->span))
                                     │    if origin.kind == Toolchain: DROP from the model
                                     ▼
                              clean program model (user program only)
                                     │
                             Builder ─► Renderer   (unchanged; see only user decls)
```

### 2. Owning module

**Analysis (M6)** — sole owner of "belongs to the user's program". Replaces `classify_origin(name)`
with file-based attribution.

### 3. Required data-structure changes

| Type | Change | Module |
|---|---|---|
| `TranslationUnit` | **+ `SourceMapper`** (built by the provider from `pp.line_markers()` + `.i` FileId) | Engine (M5/M6) |
| `External` | **`Origin origin` becomes file-derived** (`{file, kind}`); `classify_origin(name)` retired | Analysis (M6) |
| `GlobalInfo` | **+ `Origin origin`** | Analysis (M6) |
| `ProgramAnalyzer` | **+ accepts a `SourceMapper`** (or an attribution callback) | Analysis (M6) |

No frontend, semantic, strategy, or ABI change. No serialization change unless Origin must persist
(it need not — it is recomputed per analysis).

### 4. Migration plan (each step builds; suite stays 3184/0)

- **A1** — `TranslationUnit` carries a `SourceMapper`; the provider builds it. Inert (no consumer). Gate: 3184/0, byte-identical output.
- **A2** — `Origin` type + fields on `External`/`GlobalInfo`; `ProgramAnalyzer` accepts a `SourceMapper` and **populates `Origin` but does not yet filter**. Gate: 3184/0; unit test — memcpy attributed `Toolchain`, a user function `UserProgram`.
- **A3** — Analysis **filters** `Toolchain` declarations out of the model. Gate: rendered path unchanged (SAS_ECU has no inlined system headers, so nothing is dropped → **canary 9, 3184/0**); compiler path externals/globals drop ~611→~75 / ~573→~44.
- **A4** — Re-measure the corpus build. Expected: **B4b eliminated → 186/186**; B1/B3 become no-ops (kept as guards).
- **A5** — Retire the name-based `classify_origin` once A3 proves file attribution covers it.

**[OPINION] Safety property that makes A3 low-risk:** on the *rendered* path (SAS_ECU, no compiler
`.i`), there are no toolchain-origin inlined declarations, so the filter drops nothing and behaviour
is provably unchanged. The filter only bites on the compiler-driven path, which is exactly where the
noise lives.

### 5. Should this be a milestone? — **Yes: M6.5 Declaration Attribution.**

**[OPINION]** It is architecturally significant (changes what the program model *contains*), it has a
clean seam, and the impact study measured it as the single highest-leverage change in the
compiler-driven pipeline. It sits naturally between M6 (provider cut-over, done) and the harness-build
work (B-series) as **M6.5** — a small, self-contained milestone that retires a whole blocker class.

### 6. Expected impact on remaining blockers

**[MEASURED-backed estimate]**
- **Remaining compile blockers → 0.** All 12 remaining failures are B4b (Toolchain-origin) →
  attribution drops them → **186/186 compile.**
- **B1 subsumed, B3 absorbed (kept as guard), B4b never implemented** — 3 of 4 symptom fixes retired.
- **~88% of externals / ~92% of globals** stop entering the model — the stub/global machinery shrinks
  ~8×, and with it the entire "wrong stub / wrong global" defect family.
- **B2 and B4a remain** (genuine user-code rendering correctness), untouched.

**Bottom line:** M6.5 converts an open-ended, symptom-by-symptom blocker list into one root-cause fix.
It is the correct next step **before** resuming execution/coverage, because it makes the program model
mean *"the user's program"* — which every downstream stage (build, execute, coverage, report, and the
project-wide "list testable functions" view) depends on being true.

**No code changed. Design only.**
