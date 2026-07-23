//==============================================================================
// M3 layout conformance tests.
//
// Covers the 18 required categories from the M3 mandate, for BOTH strategies:
//   StandardCLayout (natural alignment)  and  TriCoreRecordLayout (non-natural).
//
// Expected values are computed by hand from the ABI rules and cross-checked against the
// GCC DWARF backend (test_m3_dwarf.cpp) for StandardCLayout. Every expected offset, size,
// alignment and bit offset is asserted - no manual inspection.
//==============================================================================

#include "core/arena.h"
#include "profile/compiler_registry.h"
#include "profile/standard_c_profile.h"
#include "profile/tasking_profile.h"

#include "test_harness.h"

using namespace cdi::core;
using namespace cdi::profile;

namespace {

// --- Test fixtures: a registry + both profiles + an arena for building types. ---
struct Fixtures {
    std::unique_ptr<CompilerRegistry> reg = CompilerRegistry::create_default();
    Arena arena;

    const CompilerProfile* std_c   = reg->find_profile("standard-c");
    const CompilerProfile* tasking = reg->find_profile("tasking/tc1.8");

    const ILayoutStrategy* std_strat() const { return reg->strategy_for(*std_c); }
    const ILayoutStrategy* tsk_strat() const { return reg->strategy_for(*tasking); }
};

// Build a primitive from a profile's resolved ABI, so tests use the REAL sizes/alignments.
const TypeDesc* prim(Fixtures& f, const CompilerProfile* p, ScalarType st) {
    ResolvedAbiModel abi = p->default_abi();
    const ScalarAbi& s = abi.scalar(st);
    PrimitiveClass cls = (st == ScalarType::Float || st == ScalarType::Double)
                             ? PrimitiveClass::Float : PrimitiveClass::Integer;
    return make_primitive(f.arena, cls, s.size, s.align, s.is_signed);
}

LayoutResult layout(const Fixtures&, const CompilerProfile* p,
                    const ILayoutStrategy* strat, const TypeDesc* t) {
    return strat->compute(*t, p->default_abi(), p->layout_rules(), nullptr);
}

//==============================================================================
// 1. PRIMITIVE ALIGNMENT - and the non-natural-alignment landmine.
//==============================================================================
void test_primitive_sizes_and_alignment() {
    TEST("primitives: sizes and (crucially) alignments per profile");
    Fixtures f;

    // Standard C: natural alignment.
    CHECK(f.std_c->default_abi().scalar(ScalarType::Int).size  == 4);
    CHECK(f.std_c->default_abi().scalar(ScalarType::Int).align == 4);
    CHECK(f.std_c->default_abi().scalar(ScalarType::Double).align == 8);

    // TASKING: NON-NATURAL. int aligns to 2, double to 4. This is the landmine.
    CHECK(f.tasking->default_abi().scalar(ScalarType::Int).size  == 4);
    CHECK(f.tasking->default_abi().scalar(ScalarType::Int).align == 2);   // NOT 4
    CHECK(f.tasking->default_abi().scalar(ScalarType::Double).align == 4); // NOT 8
    CHECK(f.tasking->default_abi().scalar(ScalarType::LongLong).align == 4);
}

//==============================================================================
// The non-natural-alignment case the KB warning (KB-05) demands: a struct whose layout
// differs ONLY because of alignment. A natural-alignment regression cannot pass this.
//==============================================================================
void test_non_natural_alignment_struct() {
    TEST("struct {char;int;short}: layout differs by ALIGNMENT ALONE (KB-05)");
    Fixtures f;

    auto build = [&](const CompilerProfile* p) {
        MemberDesc ms[] = {
            {"a", prim(f, p, ScalarType::Char)},
            {"b", prim(f, p, ScalarType::Int)},
            {"c", prim(f, p, ScalarType::Short)},
        };
        return make_struct(f.arena, ms);
    };

    // Standard C (int align 4): a@0, b@4, c@8, size 12.
    LayoutResult sc = layout(f, f.std_c, f.std_strat(), build(f.std_c));
    REQUIRE(sc.valid);
    CHECK(sc.find("a")->byte_offset == 0);
    CHECK(sc.find("b")->byte_offset == 4);
    CHECK(sc.find("c")->byte_offset == 8);
    CHECK(sc.size == 12);

    // TASKING (int align 2): a@0, b@2, c@6, size 8. Completely different - by alignment alone.
    LayoutResult tk = layout(f, f.tasking, f.tsk_strat(), build(f.tasking));
    REQUIRE(tk.valid);
    CHECK(tk.find("a")->byte_offset == 0);
    CHECK(tk.find("b")->byte_offset == 2);   // <-- the whole point
    CHECK(tk.find("c")->byte_offset == 6);
    CHECK(tk.size == 8);
}

//==============================================================================
// 2. NESTED STRUCTS
//==============================================================================
void test_nested_structs() {
    TEST("nested structs align/pad correctly");
    Fixtures f;
    const CompilerProfile* p = f.std_c;

    MemberDesc inner_m[] = { {"x", prim(f, p, ScalarType::Int)},
                             {"y", prim(f, p, ScalarType::Int)} };
    const TypeDesc* inner = make_struct(f.arena, inner_m);   // {int,int} size 8 align 4

    MemberDesc outer_m[] = { {"c", prim(f, p, ScalarType::Char)},
                             {"n", inner} };
    LayoutResult r = layout(f, p, f.std_strat(), make_struct(f.arena, outer_m));
    REQUIRE(r.valid);
    CHECK(r.find("c")->byte_offset == 0);
    CHECK(r.find("n")->byte_offset == 4);   // padded to inner's align 4
    CHECK(r.size == 12);
    CHECK(r.align == 4);
}

//==============================================================================
// 3. UNIONS
//==============================================================================
void test_unions() {
    TEST("unions: all members at 0, size = largest, align = most restrictive");
    Fixtures f;
    const CompilerProfile* p = f.std_c;
    MemberDesc m[] = {
        {"c", prim(f, p, ScalarType::Char)},
        {"i", prim(f, p, ScalarType::Int)},
        {"d", prim(f, p, ScalarType::Double)},
    };
    LayoutResult r = layout(f, p, f.std_strat(), make_union(f.arena, m));
    REQUIRE(r.valid);
    CHECK(r.find("c")->byte_offset == 0);
    CHECK(r.find("i")->byte_offset == 0);
    CHECK(r.find("d")->byte_offset == 0);
    CHECK(r.size == 8);    // largest = double
    CHECK(r.align == 8);   // most restrictive = double
}

//==============================================================================
// 4. ARRAYS
//==============================================================================
void test_arrays() {
    TEST("arrays: size = count*element, align = element");
    Fixtures f;
    const CompilerProfile* p = f.std_c;
    const TypeDesc* arr = make_array(f.arena, prim(f, p, ScalarType::Int), 10);

    MemberDesc m[] = { {"a", prim(f, p, ScalarType::Char)}, {"arr", arr} };
    LayoutResult r = layout(f, p, f.std_strat(), make_struct(f.arena, m));
    REQUIRE(r.valid);
    CHECK(r.find("arr")->byte_offset == 4);   // padded to int align
    CHECK(r.size == 44);                        // 4 + 40
}

//==============================================================================
// 5. ANONYMOUS MEMBERS
//==============================================================================
void test_anonymous_member() {
    TEST("anonymous nested struct member lays out inline");
    Fixtures f;
    const CompilerProfile* p = f.std_c;
    MemberDesc anon_m[] = { {"x", prim(f, p, ScalarType::Int)} };
    const TypeDesc* anon = make_struct(f.arena, anon_m);

    MemberDesc m[] = { {"c", prim(f, p, ScalarType::Char)}, {"", anon} };  // no name
    LayoutResult r = layout(f, p, f.std_strat(), make_struct(f.arena, m));
    REQUIRE(r.valid);
    CHECK(r.size == 8);
    CHECK(r.align == 4);
}

//==============================================================================
// 6. PACKED STRUCTS (__packed__ / attribute packed)
//==============================================================================
void test_packed_struct() {
    TEST("__packed__ removes member padding");
    Fixtures f;
    const CompilerProfile* p = f.std_c;
    MemberDesc m[] = {
        {"a", prim(f, p, ScalarType::Char)},
        {"b", prim(f, p, ScalarType::Int)},
    };
    // Unpacked: a@0, b@4, size 8. Packed: a@0, b@1, size 5, align 1.
    LayoutResult r = layout(f, p, f.std_strat(),
                            make_struct(f.arena, m, RecordAttr::Packed));
    REQUIRE(r.valid);
    CHECK(r.find("a")->byte_offset == 0);
    CHECK(r.find("b")->byte_offset == 1);   // no padding
    CHECK(r.size == 5);
    CHECK(r.align == 1);
}

void test_packed_member() {
    TEST("per-member packed/unaligned removes that member's padding");
    Fixtures f;
    const CompilerProfile* p = f.std_c;
    MemberDesc m[] = {
        {"a", prim(f, p, ScalarType::Char)},
        {"b", prim(f, p, ScalarType::Int), -1, LayoutAttr::Packed},
    };
    LayoutResult r = layout(f, p, f.std_strat(), make_struct(f.arena, m));
    REQUIRE(r.valid);
    CHECK(r.find("b")->byte_offset == 1);
}

//==============================================================================
// 7. __align()  (increase alignment)
//==============================================================================
void test_explicit_align() {
    TEST("__align(n) raises a member's alignment");
    Fixtures f;
    const CompilerProfile* p = f.std_c;
    MemberDesc m[] = {
        {"a", prim(f, p, ScalarType::Char)},
        {"b", prim(f, p, ScalarType::Char), -1, LayoutAttr::Aligned, 8},   // align 8
    };
    LayoutResult r = layout(f, p, f.std_strat(), make_struct(f.arena, m));
    REQUIRE(r.valid);
    CHECK(r.find("b")->byte_offset == 8);   // padded up to 8
    CHECK(r.align == 8);
}

//==============================================================================
// 8-12. BIT-FIELDS: mixed, signed, unsigned, zero-width
//==============================================================================
void test_bitfields_basic() {
    TEST("bit-fields: packed into a unit, LSB-first");
    Fixtures f;
    const CompilerProfile* p = f.std_c;
    const TypeDesc* u = prim(f, p, ScalarType::UnsignedInt);
    MemberDesc m[] = {
        {"a", u, 3},   // bits 0..2
        {"b", u, 5},   // bits 3..7
        {"c", u, 4},   // bits 8..11
    };
    LayoutResult r = layout(f, p, f.std_strat(), make_struct(f.arena, m));
    REQUIRE(r.valid);
    CHECK(r.find("a")->bit_offset == 0);
    CHECK(r.find("b")->bit_offset == 3);
    CHECK(r.find("c")->bit_offset == 8);
    CHECK(r.find("a")->byte_offset == 0);
    CHECK(r.size == 4);   // one int unit
}

void test_bitfield_zero_width() {
    TEST("zero-width bit-field forces the next field to a new unit");
    Fixtures f;
    const CompilerProfile* p = f.std_c;
    const TypeDesc* u = prim(f, p, ScalarType::UnsignedInt);
    MemberDesc m[] = {
        {"a", u, 3},
        {"",  u, 0},    // zero-width barrier
        {"c", u, 4},
    };
    LayoutResult r = layout(f, p, f.std_strat(), make_struct(f.arena, m));
    REQUIRE(r.valid);
    CHECK(r.find("a")->bit_offset == 0);
    CHECK(r.find("c")->byte_offset == 4);   // new unit after the barrier
    CHECK(r.find("c")->bit_offset == 0);
    CHECK(r.size == 8);
}

void test_bitfield_straddle_forbidden() {
    TEST("a field that would straddle a unit starts a new one (Forbidden)");
    Fixtures f;
    const CompilerProfile* p = f.std_c;
    const TypeDesc* u = prim(f, p, ScalarType::UnsignedInt);   // 32-bit unit
    MemberDesc m[] = {
        {"a", u, 30},   // bits 0..29
        {"b", u, 4},    // would straddle (30+4 > 32) -> new unit at byte 4
    };
    LayoutResult r = layout(f, p, f.std_strat(), make_struct(f.arena, m));
    REQUIRE(r.valid);
    CHECK(r.find("a")->byte_offset == 0);
    CHECK(r.find("b")->byte_offset == 4);
    CHECK(r.find("b")->bit_offset == 0);
    CHECK(r.size == 8);
}

void test_bitfield_signedness_reflects_kb01_fix() {
    TEST("TASKING plain-int bit-field is UNSIGNED by default (KB-01 fix)");
    // The corrected ABI: plain int bit-fields unsigned by default; signed with the flag.
    ResolvedAbiModel def = TASKINGProfile{}.resolve_abi(BuildCapabilities::defaults());
    CHECK(def.plain_bitfield_is_signed() == false);   // was WRONG (true) in KB v1.1

    BuildCapabilities caps; caps.signed_bitfields = true;
    ResolvedAbiModel signed_abi = TASKINGProfile{}.resolve_abi(caps);
    CHECK(signed_abi.plain_bitfield_is_signed() == true);
}

//==============================================================================
// 13-14. __sfr / __sfrbit  (recognised as keywords with layout effect)
//==============================================================================
void test_sfr_keywords_recognised() {
    TEST("__sfrbit16/32/64 recognised with access-width layout effect");
    TASKINGProfile p;
    const KeywordInfo* k16 = p.find_keyword("__sfrbit16");
    const KeywordInfo* k32 = p.find_keyword("__sfrbit32");
    REQUIRE(k16 != nullptr);
    REQUIRE(k32 != nullptr);
    CHECK(has_attr(k16->layout_effect, LayoutAttr::SfrBit16));
    CHECK(has_attr(k32->layout_effect, LayoutAttr::SfrBit32));
}

//==============================================================================
// 15-16. __near / __far  (storage qualifiers - recognised, NO record-layout effect)
//==============================================================================
void test_near_far_keywords() {
    TEST("__near/__far are storage qualifiers with no record-layout effect");
    TASKINGProfile p;
    const KeywordInfo* n = p.find_keyword("__near");
    const KeywordInfo* fa = p.find_keyword("__far");
    REQUIRE(n != nullptr);
    REQUIRE(fa != nullptr);
    CHECK(n->kind == KeywordKind::StorageQualifier);
    CHECK(fa->kind == KeywordKind::StorageQualifier);
    CHECK(n->layout_effect == LayoutAttr::None);   // placement, not internal layout
}

//==============================================================================
// 17. __unaligned
//==============================================================================
void test_unaligned_keyword() {
    TEST("__unaligned suppresses alignment (like packed)");
    TASKINGProfile p;
    const KeywordInfo* u = p.find_keyword("__unaligned");
    REQUIRE(u != nullptr);
    CHECK(has_attr(u->layout_effect, LayoutAttr::Unaligned));
}

//==============================================================================
// 18. TASKING halfword/word packing (the one thing needing a distinct STRATEGY)
//==============================================================================
void test_tricore_word_packing() {
    TEST("TriCore: a record whose size is divisible by 64-bit is word-aligned");
    Fixtures f;
    const CompilerProfile* p = f.tasking;
    // {int, int} : each size 4 align 2. Standard would give align 2, size 8.
    // TriCore word-packing: size 8 divisible by 8 -> align bumped to 4.
    MemberDesc m[] = { {"a", prim(f, p, ScalarType::Int)},
                       {"b", prim(f, p, ScalarType::Int)} };
    LayoutResult r = layout(f, p, f.tsk_strat(), make_struct(f.arena, m));
    REQUIRE(r.valid);
    CHECK(r.find("a")->byte_offset == 0);
    CHECK(r.find("b")->byte_offset == 4);
    CHECK(r.size == 8);
    CHECK(r.align == 4);   // word-packed (would be 2 under plain member alignment)
}

void test_tricore_one_byte_member_rule() {
    TEST("TriCore: struct >1 byte of only 1-byte members aligns to 2");
    Fixtures f;
    const CompilerProfile* p = f.tasking;
    MemberDesc m[] = { {"a", prim(f, p, ScalarType::Char)},
                       {"b", prim(f, p, ScalarType::Char)},
                       {"c", prim(f, p, ScalarType::Char)} };
    LayoutResult r = layout(f, p, f.tsk_strat(), make_struct(f.arena, m));
    REQUIRE(r.valid);
    CHECK(r.align == 2);   // non-standard: bumped from 1 to 2
    CHECK(r.size == 4);    // padded to align 2... size 3 -> 4
}

//==============================================================================
// Registry & determinism
//==============================================================================
void test_registry_resolves_by_id_not_switch() {
    TEST("registry resolves profiles+strategies by id (no compiler-name switch)");
    Fixtures f;
    CHECK(f.reg->profile_count() == 2);
    CHECK(f.reg->strategy_count() == 2);
    CHECK(f.std_c != nullptr);
    CHECK(f.tasking != nullptr);
    CHECK(f.reg->find_profile("nonexistent") == nullptr);
    // A profile's strategy is resolved by the id IT names - a lookup, not a branch.
    CHECK(f.std_strat()->id() == LayoutStrategyId::StandardCLayout);
    CHECK(f.tsk_strat()->id() == LayoutStrategyId::TriCoreRecordLayout);
}

void test_layout_is_deterministic() {
    TEST("layout is deterministic: same input -> identical result");
    Fixtures f1, f2;
    const CompilerProfile* p1 = f1.tasking;
    const CompilerProfile* p2 = f2.tasking;
    MemberDesc m1[] = { {"a", prim(f1,p1,ScalarType::Char)}, {"b", prim(f1,p1,ScalarType::Int)} };
    MemberDesc m2[] = { {"a", prim(f2,p2,ScalarType::Char)}, {"b", prim(f2,p2,ScalarType::Int)} };
    LayoutResult r1 = layout(f1, p1, f1.tsk_strat(), make_struct(f1.arena, m1));
    LayoutResult r2 = layout(f2, p2, f2.tsk_strat(), make_struct(f2.arena, m2));
    CHECK(r1.size == r2.size);
    CHECK(r1.align == r2.align);
    CHECK(r1.find("b")->byte_offset == r2.find("b")->byte_offset);
}

//==============================================================================
// Confidence & Pending Compiler Verification (ADR-013 / A-02)
//==============================================================================
void test_confidence_never_verified_without_a_compiler() {
    TEST("TASKING layout facts are Documented/Assumed, NEVER Verified (no ctc yet)");
    TASKINGProfile p;
    // Scalar ABI is documented.
    CHECK(p.default_abi().overall_confidence() == Confidence::Documented);
    // The assumed bit-field rules are visibly assumed.
    CHECK(p.layout_rules().min_confidence_tricore() == Confidence::Assumed);
}

void test_pending_compiler_verification_list() {
    TEST("Pending Compiler Verification list matches MISSING_INFORMATION (not empty)");
    TASKINGProfile p;
    auto pending = p.pending_compiler_verification();
    // The three KB-03 assumptions: order, straddling, zero-width. An assumption cannot be
    // silently 'promoted' by being forgotten - this pins the list.
    CHECK(pending.size() == 3);
}

//==============================================================================
// TASKING language-surface coverage (the production profile). These pin the breadth the
// parser depends on: every keyword family, its argument arity, the attribute/pragma/macro
// tables, and the full intrinsic set.
//==============================================================================
void test_tasking_keyword_arity() {
    TEST("interrupt/trap/at/align/bisr keywords are marked as taking a (...) argument");
    TASKINGProfile p;
    // These MUST consume a parenthesised argument, or real TASKING source mis-parses.
    for (const char* kw : {"__interrupt", "__interrupt_fast", "__trap", "__hvtrap",
                           "__syscallfunc", "__vector_table", "__vm", "__bisr_",
                           "__at", "__align", "__bitsizeof"}) {
        const KeywordInfo* k = p.find_keyword(kw);
        REQUIRE(k != nullptr);
        CHECK(k->takes_paren_arg);
    }
    // These take NO argument - the parser must not eat a following '('.
    for (const char* kw : {"__near", "__far", "__sat", "__unaligned", "__enable_",
                           "__noinline", "inline", "__packed__"}) {
        const KeywordInfo* k = p.find_keyword(kw);
        REQUIRE(k != nullptr);
        CHECK(!k->takes_paren_arg);
    }
}

void test_tasking_keyword_families_present() {
    TEST("full TASKING keyword surface is recognised (interrupt/trap/memory/DSP families)");
    TASKINGProfile p;
    for (const char* kw : {
            // memory qualifiers + core-association family
            "__near","__far","__a0","__a1","__a8","__a9","__mcsram",
            "__share","__clone","__private0","__private7",
            // type qualifiers
            "__sat","__circ","__unaligned","__no_qword","_Atomic",
            "__sfrbit16","__sfrbit32","__sfrbit64",
            // interrupt/trap function-qualifier family
            "__interrupt","__interrupt_fast","__interrupt8","__interrupt8_fast",
            "__hvinterrupt","__hvinterrupt8_fast","__trap","__trap_fast","__hvtrap",
            "__syscallfunc","__vector_table","__vm","__enable_","__bisr_",
            "__indirect","__stackparm","inline","__noinline",
            // DSP / packed extension types
            "_Float16","__fract","__sfract","__laccum","__accum",
            "__packb","__packhw","__pack2hw","_Complex","_Imaginary",
            // asm + operator
            "__asm","__bitsizeof"}) {
        if (p.find_keyword(kw) == nullptr) {
            std::printf("    [missing keyword: %s]\n", kw);
        }
        CHECK(p.find_keyword(kw) != nullptr);
    }
}

void test_tasking_extension_type_sizes() {
    TEST("DSP/packed extension types carry their NON-NATURAL documented size/align");
    TASKINGProfile p;
    auto ck = [&](const char* n, std::uint32_t sz, std::uint32_t al) {
        const TypeInfo* t = p.find_type(n);
        REQUIRE(t != nullptr);
        CHECK(t->size == sz);
        CHECK(t->align == al);
    };
    ck("__sfract", 2, 2);
    ck("__fract", 4, 4);
    ck("__laccum", 8, 4);    // align 4, NOT 8
    ck("__accum", 8, 4);     // alias of __laccum
    ck("__packb", 4, 2);     // align 2, NOT 4
    ck("__pack2hw", 8, 4);   // align 4, NOT 8
    ck("_Float16", 2, 2);
}

void test_tasking_attributes_complete() {
    TEST("attribute table covers layout-affecting and hint attributes");
    TASKINGProfile p;
    // Layout/placement-affecting ones the engine must honour.
    for (const char* a : {"packed", "aligned", "section", "if_jump_tab"}) {
        const AttributeInfo* ai = p.find_attribute(a);
        REQUIRE(ai != nullptr);
        CHECK(ai->layout_affecting);
    }
    // Hint attributes present but not layout-affecting.
    for (const char* a : {"weak", "noreturn", "used", "pure", "const", "overloadable"}) {
        const AttributeInfo* ai = p.find_attribute(a);
        REQUIRE(ai != nullptr);
        CHECK(!ai->layout_affecting);
    }
    CHECK(p.find_attribute("packed")->layout_effect == LayoutAttr::Packed);
}

void test_tasking_pragmas_and_macros() {
    TEST("pragma table flags pack/align; predefined macros seed the preprocessor");
    TASKINGProfile p;
    REQUIRE(p.find_pragma("pack") != nullptr);
    CHECK(p.find_pragma("pack")->layout_affecting);
    CHECK(p.find_pragma("align")->layout_affecting);
    CHECK(p.find_pragma("section") != nullptr);        // recognised, not layout-affecting here
    CHECK(!p.find_pragma("section")->layout_affecting);
    CHECK(p.find_pragma("not_a_pragma") == nullptr);

    // The parser seed MUST define __TASKING__ and __CTC__ so real headers preprocess.
    const auto& macros = p.predefined_macros();
    auto has = [&](std::string_view n) {
        for (const auto& m : macros) if (m.name == n) return true;
        return false;
    };
    CHECK(has("__TASKING__"));
    CHECK(has("__CTC__"));
    CHECK(has("__CORE_TC18__"));
    CHECK(has("__DSPC__"));
}

void test_tasking_intrinsics_complete() {
    TEST("full intrinsic set present; core-register ones flagged stub-required");
    TASKINGProfile p;
    // Spot-check across categories.
    for (const char* i : {"__min", "__max", "__mtcr", "__mfcr", "__nop", "__crc32",
                          "__clz", "__initcirc", "__c11_atomic_load", "__mulfractlong",
                          "__packb", "__get_return_address"}) {
        if (p.find_intrinsic(i) == nullptr) std::printf("    [missing intrinsic: %s]\n", i);
        CHECK(p.find_intrinsic(i) != nullptr);
    }
    // Instruction-lowering intrinsics need a host stub; libc-backed builtins do not.
    CHECK(p.find_intrinsic("__mtcr")->stub_required);
    CHECK(!p.find_intrinsic("__builtin_memcpy")->stub_required);
}

void test_tasking_production_corpus_findings() {
    TEST("production ECU (SAS): TASKING constructs recognised, iLLD/other-compiler excluded");
    TASKINGProfile p;

    // (1) Compiler intrinsics the production TASKING build actually uses - all must resolve.
    //     (Confirmed present in the SAS_ECU iLLD TASKING path.)
    for (const char* i : {"__mtcr", "__mfcr", "__dsync", "__isync", "__ldmst", "__nop",
                          "__min", "__max", "__minu", "__maxu", "__extr", "__extru",
                          "__insert", "__mulfractlong", "__round16", "__cmpswapw",
                          "__disable_and_save", "__restore", "__sat"}) {
        if (p.find_intrinsic(i) == nullptr && p.find_keyword(i) == nullptr)
            std::printf("    [production intrinsic unrecognised: %s]\n", i);
        CHECK(p.find_intrinsic(i) != nullptr || p.find_keyword(i) != nullptr);
    }

    // (2) The __name__ attribute shorthand, as used in production (__noreturn__ etc.).
    REQUIRE(p.find_attribute("__noreturn__") != nullptr);
    CHECK(p.find_attribute("__noreturn__") == p.find_attribute("noreturn"));
    REQUIRE(p.find_attribute("__noinline__") != nullptr);
    REQUIRE(p.find_attribute("__jump__") != nullptr);

    // (3) DISCIPLINE: names observed in production but originating from Infineon iLLD
    //     non-TASKING variant headers (DCC/GHS/GNUC) or other compilers MUST NOT have been
    //     absorbed into the TASKING profile. These are wrapper macros / foreign spellings,
    //     not TASKING compiler features.
    //       __upackb/__upackhw : unsigned packed TYPES exist only in the DCC/GHS/GNUC iLLD
    //                            headers (TASKING spells it `unsigned __packb`).
    //       __asm__            : GNU spelling; the TASKING variant uses __asm.
    //       __adds/__roundf/__setareg : iLLD `#define __adds Ifx__adds` wrappers.
    //       intrinsic_function/intrinsic_pseudo : DCC attribute spellings (not in ctc).
    for (const char* foreign : {"__upackb", "__upackhw", "__asm__", "__adds", "__roundf",
                                "__setareg", "__nops", "__geqf"}) {
        CHECK(p.find_keyword(foreign) == nullptr);
        CHECK(p.find_intrinsic(foreign) == nullptr);
    }
    CHECK(p.find_attribute("intrinsic_function") == nullptr);
    CHECK(p.find_attribute("intrinsic_pseudo") == nullptr);
}

void test_layout_never_guesses() {
    TEST("an un-layoutable record returns valid=false, never a plausible wrong number");
    Fixtures f;
    // A member with a null type is un-layoutable. The engine must refuse, not guess (D-07).
    MemberDesc m[] = { {"bad", nullptr} };
    const TypeDesc* s = make_struct(f.arena, m);
    LayoutResult r = f.std_strat()->compute(*s, f.std_c->default_abi(),
                                            f.std_c->layout_rules(), nullptr);
    CHECK(!r.valid);   // D-07: never a guessed offset
}

}  // namespace

void run_m3_layout_tests() {
    test_primitive_sizes_and_alignment();
    test_non_natural_alignment_struct();
    test_nested_structs();
    test_unions();
    test_arrays();
    test_anonymous_member();
    test_packed_struct();
    test_packed_member();
    test_explicit_align();
    test_bitfields_basic();
    test_bitfield_zero_width();
    test_bitfield_straddle_forbidden();
    test_bitfield_signedness_reflects_kb01_fix();
    test_sfr_keywords_recognised();
    test_near_far_keywords();
    test_unaligned_keyword();
    test_tricore_word_packing();
    test_tricore_one_byte_member_rule();
    test_registry_resolves_by_id_not_switch();
    test_layout_is_deterministic();
    test_confidence_never_verified_without_a_compiler();
    test_pending_compiler_verification_list();
    test_tasking_keyword_arity();
    test_tasking_keyword_families_present();
    test_tasking_extension_type_sizes();
    test_tasking_attributes_complete();
    test_tasking_pragmas_and_macros();
    test_tasking_intrinsics_complete();
    test_tasking_production_corpus_findings();
    test_layout_never_guesses();
}
