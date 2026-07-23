// profile/type_desc.h - abstract type descriptions.
//
// PURPOSE
//   The layout engine's INPUT. A self-contained, parser-independent description of a C
//   type, sufficient to compute size/align/offset/bit-offset - and nothing more.
//
// RESPONSIBILITY
//   Describe *what a type is*, structurally. It does NOT describe where the type came
//   from, what it is called in source, or how it was spelled. No file, no span, no AST.
//
// DEPENDENCIES
//   Core (arena, string_view). Nothing else. In particular: NO Frontend, NO Model, NO
//   parser node of any kind (ADR-010 - "layout consumes abstract type descriptions only").
//
// THREAD SAFETY
//   Immutable after construction. A TypeDesc tree is built once (typically in an arena)
//   and then read concurrently by any number of layout calls. Safe to share.
//
// COMPLEXITY
//   Construction O(nodes). The tree is a DAG in practice (shared primitives) but is
//   treated as a tree by consumers; the layout engine does not recurse without bound
//   because record nesting is finite by construction (C has no infinitely-nested types;
//   recursion only ever appears through POINTERS, which are leaves here).
//
// WHY ABSTRACT, NOT AST (the load-bearing design point)
//   1. It is literally ADR-010's signature: ComputeLayout(recordShape, abi, rules).
//   2. Testability: a conformance case is ~5 lines of C++, not a C file + a parse. That
//      is what makes a suite of THOUSANDS feasible and fast.
//   3. The Driver Generator has NO AST but still needs offsets. An AST-only layout engine
//      would be unusable by half its callers.
//   4. Compiler attributes arrive as NEUTRAL, profile-resolved facts (LayoutAttr), never
//      as a TASKING/GCC keyword spelling. The engine never sees "__packed__".

#pragma once

#include "core/arena.h"

#include <cstdint>
#include <span>
#include <string_view>

namespace cdi::profile {

// What kind of type this node is.
enum class TypeKind : std::uint8_t {
    Primitive = 0,   // a built-in scalar; carries an explicit size/align/signedness
    Pointer,         // a pointer; size/align come from the ABI, pointee is informational
    Array,           // element type + count
    Struct,          // record with sequential, non-overlapping members
    Union,           // record with overlapping members (all at offset 0)
    Enum,            // an enumeration; its underlying integer type is resolved per profile
};

// The semantic class of a primitive. NEUTRAL - never a compiler type name.
//
// The profile maps a compiler's spelling (`__fract`, `__packb`, ...) onto one of these;
// the layout engine reasons about the class, never the spelling. This is ADR-001 at the
// type-system level.
enum class PrimitiveClass : std::uint8_t {
    Void = 0,
    Bool,
    Integer,      // char / short / int / long / long long (signedness in `is_signed`)
    Float,        // float / double / long double / _Float16
    FixedPoint,   // __fract / __laccum family (mapped here by the profile)
    Packed,       // __packb / __packhw (SIMD-lane scalars)
    Complex,
};

// Per-member layout attributes. NEUTRAL, profile-resolved.
//
// The parser asks the profile "what is __packed__?" and gets back a bit in this set. The
// layout engine consumes the bits. It never learns the keyword. Bit flags so a member
// can carry several (e.g. packed + aligned).
enum class LayoutAttr : std::uint32_t {
    None       = 0,
    Packed     = 1u << 0,   // suppress this member's alignment (align -> 1)
    Unaligned  = 1u << 1,   // TASKING __unaligned; same effect as Packed for layout
    Aligned    = 1u << 2,   // force alignment up to `explicit_align` (attribute __align(n))
    SfrBit16   = 1u << 3,   // TASKING __sfrbit16 - forces record access width 2
    SfrBit32   = 1u << 4,   // __sfrbit32 - access width 4
    SfrBit64   = 1u << 5,   // __sfrbit64 - access width 8
};

[[nodiscard]] constexpr LayoutAttr operator|(LayoutAttr a, LayoutAttr b) noexcept {
    return static_cast<LayoutAttr>(static_cast<std::uint32_t>(a) | static_cast<std::uint32_t>(b));
}
[[nodiscard]] constexpr bool has_attr(LayoutAttr set, LayoutAttr flag) noexcept {
    return (static_cast<std::uint32_t>(set) & static_cast<std::uint32_t>(flag)) != 0;
}

// Record-level attributes (apply to the whole struct/union).
enum class RecordAttr : std::uint32_t {
    None       = 0,
    Packed     = 1u << 0,   // struct __packed__ - marks all members unaligned
    Pack2      = 1u << 1,   // #pragma pack 2 - halfword packing
    Aligned    = 1u << 2,   // whole record forced to `explicit_align`
};

[[nodiscard]] constexpr RecordAttr operator|(RecordAttr a, RecordAttr b) noexcept {
    return static_cast<RecordAttr>(static_cast<std::uint32_t>(a) | static_cast<std::uint32_t>(b));
}
[[nodiscard]] constexpr bool has_attr(RecordAttr set, RecordAttr flag) noexcept {
    return (static_cast<std::uint32_t>(set) & static_cast<std::uint32_t>(flag)) != 0;
}

struct TypeDesc;   // forward

// One member of a struct or union.
struct MemberDesc {
    std::string_view name;                 // for diagnostics / DWARF diffing; not hashed into layout
    const TypeDesc*  type = nullptr;

    // Bit-field width. -1 = not a bit-field. 0 = a zero-width bit-field (an unnamed
    // alignment barrier). >0 = an N-bit field.
    std::int32_t     bit_width = -1;

    LayoutAttr       attrs = LayoutAttr::None;
    std::uint32_t    explicit_align = 0;   // for LayoutAttr::Aligned; power of two

    [[nodiscard]] constexpr bool is_bitfield() const noexcept { return bit_width >= 0; }
    [[nodiscard]] constexpr bool is_zero_width() const noexcept { return bit_width == 0; }
};

// The type description node.
//
// A tagged union, but written as a plain struct with all fields present rather than a
// C++ std::variant: it lives in an arena (trivially destructible - std::variant of
// non-trivial types is not), and the flat form is trivially serializable for capturing a
// layout bug as a replayable test case.
struct TypeDesc {
    TypeKind kind = TypeKind::Primitive;

    // --- Primitive ---
    PrimitiveClass prim_class = PrimitiveClass::Void;
    std::uint32_t  prim_size  = 0;   // bytes. From the profile's primitive catalogue.
    std::uint32_t  prim_align = 0;   // bytes. MAY be non-natural (TASKING int -> 2).
    bool           is_signed  = false;

    // --- Pointer / Array element ---
    const TypeDesc* pointee = nullptr;   // Pointer: informational. Array: the element.
    std::uint64_t   array_count = 0;     // Array only.

    // --- Struct / Union ---
    std::span<const MemberDesc> members;   // arena-owned
    RecordAttr    record_attrs   = RecordAttr::None;
    std::uint32_t explicit_align = 0;      // for RecordAttr::Aligned
    std::string_view tag;                  // for diagnostics / DWARF diffing

    // --- Enum ---
    const TypeDesc* enum_underlying = nullptr;   // the resolved integer type

    // Convenience constructors kept out of the struct to keep it POD-ish; see below.
};

// -------- Builders. Allocate into an arena; return a stable pointer. --------
//
// These exist so a test (or a lowering step) can construct a type tree readably:
//
//   const TypeDesc* i32 = make_primitive(a, PrimitiveClass::Integer, 4, 2, true);
//   const TypeDesc* s   = make_struct(a, { {"x", i32}, {"y", i32} });
//
// The arena owns everything; nothing is freed individually (Arena never runs
// destructors - which is why TypeDesc/MemberDesc are trivially destructible).

[[nodiscard]] const TypeDesc* make_primitive(core::Arena& a, PrimitiveClass cls,
                                             std::uint32_t size, std::uint32_t align,
                                             bool is_signed) noexcept;

[[nodiscard]] const TypeDesc* make_pointer(core::Arena& a, std::uint32_t ptr_size,
                                           std::uint32_t ptr_align,
                                           const TypeDesc* pointee = nullptr) noexcept;

[[nodiscard]] const TypeDesc* make_array(core::Arena& a, const TypeDesc* element,
                                         std::uint64_t count) noexcept;

// Copies `members` into the arena. `record_attrs`/`explicit_align` optional.
[[nodiscard]] const TypeDesc* make_struct(core::Arena& a,
                                          std::span<const MemberDesc> members,
                                          RecordAttr attrs = RecordAttr::None,
                                          std::uint32_t explicit_align = 0) noexcept;

[[nodiscard]] const TypeDesc* make_union(core::Arena& a,
                                         std::span<const MemberDesc> members,
                                         RecordAttr attrs = RecordAttr::None,
                                         std::uint32_t explicit_align = 0) noexcept;

[[nodiscard]] const TypeDesc* make_enum(core::Arena& a, const TypeDesc* underlying) noexcept;

}  // namespace cdi::profile
