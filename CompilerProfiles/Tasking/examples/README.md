# Examples — TASKING TriCore feature test cases

Each example gives, per the CAN Do It spec:
- **Keyword / feature**
- **Input code**
- **Expected parser behaviour**
- **Expected AST** (sketch)

Two forms are provided:
- `parser_test_cases.json` — machine-readable set (one object per feature) intended to seed the Parser/AST-Builder test suite. Fields: `id`, `feature`, `input`, `expectedParserBehavior`, `expectedAst`, `notes`.
- The `*.md` files below — human-readable walkthroughs grouped by category.

| File | Covers |
|---|---|
| `parser_test_cases.json` | All features, machine-readable |
| `01_data_types.md` | fract/packed/_Float16/bitsizeof/unaligned/packed |
| `02_memory_and_absolute.md` | near/far/aN, __at, SFR bit-fields, core association |
| `03_functions_interrupts.md` | inline, interrupt/trap, syscallfunc, stackparm |
| `04_attributes_pragmas.md` | attributes + pragmas (layout, symbol, section) |
| `05_intrinsics_inline_asm.md` | intrinsics + __asm() |

The AST sketches use a compact notation:
`TranslationUnit > VarDecl{name, type, quals:[...], attrs:[...], placement:{...}}` etc. They are illustrative targets, not a fixed schema — adapt to the CAN Do It AST node model.
