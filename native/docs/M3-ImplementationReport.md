# M3 Implementation Report — Compiler Profiles + Layout Engine

Status: implemented, building clean (Debug+Release, `/W4 /WX`), **2534 unit tests pass**.
This report records what was built, how it was validated, the benchmark, and the facts that
remain **Pending Compiler Verification**. It is a report, not a new design document — the
architecture is Architecture v1.2 (frozen); nothing here changes it.

## 1. What was built

**Profile infrastructure** (compiler-independent): `CompilerProfile` interface, `CompilerRegistry`
(composition root, id-based resolution — no `switch` on compiler), `BuildCapabilities`,
`ResolvedAbiModel`, `ILayoutStrategy`, `IValidationBackend`/`IProbeGenerator`, and the neutral
value types (`KeywordInfo`, `TypeInfo`, `AttributeInfo`, `IntrinsicInfo`, `PragmaInfo`,
`MacroDef`). ADR-015 is honoured: a profile does not *have* an ABI, it `resolve_abi(caps)`.

**Layout engine** (consumes abstract `TypeDesc` only — no parser/AST/Model dependency):
- `StandardCLayout` — the shared algorithm (records, unions, bit-field units, arrays, packing,
  explicit alignment, tail padding). Parameterised entirely by `ResolvedAbiModel` + `LayoutRules`.
- `TriCoreRecordLayout` — overrides **only** `finalize_record_align` for TASKING halfword/word
  packing and the one-byte-member rule. This is the production layout strategy.

**Two profiles:**
- `StandardCProfile` — reference architecture only (natural-alignment ILP32). Exists to validate
  the generic algorithm and enable GCC/DWARF verification. Not the product.
- `TASKINGProfile` — the production profile. Non-natural ABI (`int` size 4 / **align 2**,
  `double` size 8 / **align 4**, `long long` align 4, pointers always 4), option-aware
  (`--uchar`, `--signed-bitfields`, `--integer-enumeration`), `TriCoreRecordLayout`.

## 2. TASKING language surface (the customer-facing coverage)

Transcribed comprehensively from the KB (source-of-truth priority: Architecture v1.2 KB):

| Registry | Count | Notes |
|---|---|---|
| Keywords | ~60 lexemes | memory qualifiers (`__near`/`__far`/`__aN`/`__mcsram`), core-association (`__share`/`__clone`/`__private0..7`), type qualifiers (`__sat`/`__circ`/`__unaligned`/`__no_qword`/`_Atomic`/`__sfrbitNN`), the full interrupt/trap family (`__interrupt[_fast/8]`, `__hvinterrupt*`, `__trap[_fast]`, `__hvtrap`, `__syscallfunc`, `__vector_table`, `__vm`, `__enable_`, `__bisr_`), DSP/packed type keywords, `__asm`, `__bitsizeof` |
| Extension types | 8 | `_Float16`, `__sfract/__fract/__laccum/__accum`, `__packb/__packhw/__pack2hw` — documented **non-natural** sizes/alignments |
| Attributes | 25 | full `__attribute__` set; `layout_affecting` flags `packed`/`aligned`/`section`/`if_jump_tab`; `__name__` shorthand supported |
| Intrinsics | 124 | complete `intrinsic_functions.json` set; `stub_required` flags the ~121 that need host emulation for unit testing |
| Pragmas | 60 | `layout_affecting` flags `pack`/`align` |
| Predefined macros | 11 | parser seed (`__TASKING__`, `__CTC__`, `__CORE_TC18__`, `__DSPC__`, …) so real headers preprocess |

**Parser-critical metadata added:** each keyword records `takes_paren_arg` (e.g. `__interrupt(3)`,
`__at(0x8000)`, `__align(8)` consume a `(...)`; `__near`/`__sat` do not) and `cpp_unsupported`.
Without arity, real TASKING source mis-tokenises. `find_pragma` and `predefined_macros` were
added to the interface as optional (default-empty) virtuals, so StandardCProfile is untouched.

## 3. Validation against a real compiler (StandardCLayout)

`GccDwarfBackend` compiles a probe with `tricore-elf-gcc`, dumps DWARF, and reads back the
layout. **Key discovery:** `tricore-elf-gcc` is *not* a natural-alignment compiler — it follows
the TriCore EABI (`double` aligns to **4**, not 8). So the test derives the compiler's ABI
**empirically** (probing each scalar's size/align from DWARF) and asserts `StandardCLayout`
reproduces the compiler's struct layouts byte-for-byte. Verified: scalars, structs, nested,
unions, arrays, double-alignment; bit-field per-field placement (byte/bit offset, width).

- **Documented divergence:** GCC's whole-struct bit-field *storage sizing* is target-specific
  (minimal-byte allocation; `unsigned` bit-fields don't propagate int's 4-byte alignment). The
  bit *placement* matches byte-for-bit; only the enclosing size differs. Baking one compiler's
  bit-field quirk into a "Standard C" strategy would be over-fitting, so the test verifies
  placement and prints the sizing divergence rather than asserting false equality.
- GCC **cannot** validate TASKING layout (different ABI). TASKING facts stay Documented/Assumed
  until a real `ctc.exe` promotes them via the same `IValidationBackend` seam — designed so
  adding a `TaskingDwarfBackend` is a registration change, no implementation change.

## 4. Production-corpus validation (SAS_ECU)

The Infineon TC33A Steering ECU (~61.6 kLOC TASKING build) is used as a standing regression
corpus. Findings are origin-classified in `CompilerProfiles/Tasking/OBSERVED_IN_PRODUCTION.md`:
- The corpus **confirmed** the profile's intrinsic/keyword/pragma/attribute coverage.
- It drove **one new feature**: the `__name__` attribute shorthand (`__noreturn__` etc.).
- It surfaced constructs that were **deliberately excluded** as non-TASKING (Infineon iLLD
  DCC/GHS/GNUC variant headers: `intrinsic_function`/`intrinsic_pseudo` attributes, `__upackb`
  types, `#pragma GCC`, `Ifx__*` wrappers, `__asm__`). A regression test pins the exclusion.
- It validated why the `__TASKING__` macro seed is load-bearing: iLLD selects its compiler
  variant with `#if defined(__DCC__) … #elif defined(__TASKING__) …`; seeding `__TASKING__`
  structurally excludes the foreign constructs, no parser special-casing.

## 5. Benchmark (100k layouts, Release)

Production path (`TriCoreRecordLayout` + TASKING ABI) on an 11-member ECU-shaped struct
(nested record + bit-field run + array; size 68, align 4):

| Metric | Value |
|---|---|
| Throughput | ~1.76 M layouts/s (**569 ns/layout**) |
| Heap allocations | 2.00 / layout (the `LayoutResult` member vector for the outer + nested record) |
| Heap churn | 672 bytes / layout |
| Peak working set | 24.6 MB |

The 2 allocations/layout are the `std::vector<MemberLayout>` results (one per record, recursing
into the nested struct). This is well within budget; per ADR-014 governance we do not optimise
without a measured problem, and 569 ns/layout is not one. If layout ever moves onto a hot path,
the obvious lever is arena-backed result storage.

## 6. Pending Compiler Verification (still Assumed — awaiting real ctc.exe)

Pinned by `test_pending_compiler_verification_list` so an assumption can never be silently
promoted by being forgotten (MISSING_INFORMATION.md §3/§5):

1. **Bit-field order** — LSB-first (assumed).
2. **Bit-field straddling** — forbidden across the declared-type unit (assumed).
3. **Bit-field zero-width** — aligns to next unit (assumed).

Also Documented-not-yet-Verified (promote when `ctc` is available): all TASKING scalar
sizes/alignments, and the halfword/word-packing edge cases in `TriCoreRecordLayout`. The
legitimate promotion path is a licensed `ctc` build (AURIX IDE / headless) feeding a
`TaskingDwarfBackend`; `tricore-elf-gcc` cannot promote them (wrong ABI).
