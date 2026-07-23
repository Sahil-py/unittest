// frontend/ast.h - the compiler-independent Abstract Syntax Tree (M4 Phase 4).
//
// PURPOSE
//   The parser's output: nodes describing declarations, statements, expressions and types
//   for a translation unit. COMPILER-INDEPENDENT by design - a TASKING `__near`/`__packed__`
//   becomes a generic Attribute/qualifier here, never a special node. No layout, no semantic
//   resolution, no code generation live in these nodes (those are later milestones).
//
// MEMORY
//   Every node is arena-allocated and never individually freed (Core::Arena). Child lists are
//   std::span<T*> backed by the arena, so a node is a trivially-copyable POD of pointers.
//   Nothing here owns a std::vector or std::string - string_views point into source buffers
//   or arena text, both of which outlive the AST.
//
// DEPENDENCIES  Core (SourceSpan, Arena). frontend/token (for operator spellings).

#pragma once

#include "core/source_location.h"

#include <cstdint>
#include <span>
#include <string_view>

namespace cdi::frontend {

struct Expr;
struct Stmt;
struct Decl;
struct Type;
struct Attr;

// ---------------------------------------------------------------------------
// Attributes / extension qualifiers - the ONLY channel through which a compiler-specific
// spelling reaches the AST. `__packed__`, `__near`, `__interrupt(3)`, `__attribute__((x))`
// all land here as generic metadata; the parser learned them from the CompilerProfile.
// ---------------------------------------------------------------------------
struct Attr {
    std::string_view    name;          // "packed", "near", "interrupt", "aligned" ...
    std::span<Expr*>    args;          // parenthesised arguments, if any (e.g. interrupt(3))
    core::SourceSpan    span;
};

// ---------------------------------------------------------------------------
// Types (parse-time; NOT resolved or laid out).
// ---------------------------------------------------------------------------
enum class TypeKind : std::uint8_t {
    Builtin,     // void/char/int/... (see BuiltinBits)
    Typedef,     // a typedef-name
    Tag,         // struct/union/enum (named and/or defined)
    Pointer,
    Array,
    Function,
    Extension,   // a profile extension type: __fract, __packb, _Float16 ...
};

// Bit flags for a builtin type's specifier soup (`unsigned long int` etc.).
enum BuiltinBits : std::uint32_t {
    BT_void=1<<0, BT_char=1<<1, BT_short=1<<2, BT_int=1<<3, BT_long=1<<4, BT_longlong=1<<5,
    BT_float=1<<6, BT_double=1<<7, BT_signed=1<<8, BT_unsigned=1<<9, BT_bool=1<<10,
    BT_complex=1<<11, BT_imaginary=1<<12, BT_float16=1<<13,
};

enum class TagKind : std::uint8_t { None, Struct, Union, Enum };

// Type qualifier flags (ISO + a bucket for extension qualifiers, which are also kept in attrs).
enum QualBits : std::uint32_t {
    Q_const=1<<0, Q_volatile=1<<1, Q_restrict=1<<2, Q_atomic=1<<3,
};

struct Type {
    TypeKind         kind = TypeKind::Builtin;
    std::uint32_t    builtin = 0;         // Builtin/Extension: BuiltinBits
    std::uint32_t    quals   = 0;         // QualBits
    std::string_view name;                // Typedef/Tag/Extension name
    TagKind          tag = TagKind::None; // for Tag
    Decl*            tag_def = nullptr;    // struct/union/enum definition, if written inline
    Type*            inner = nullptr;      // Pointer pointee / Array elem / Function return
    Expr*            array_size = nullptr; // Array (may be null for [])
    std::span<Decl*> params;               // Function parameters (ParamDecl)
    bool             variadic = false;
    std::span<Attr*> attrs;                // attached attributes / extension qualifiers
    core::SourceSpan span;

    // A Typedef/Tag type is a NAME REFERENCE until semantic analysis binds it. `implicit`
    // marks a name the PARSER guessed was a type (recovery for a missing header) - semantics
    // must resolve it or diagnose it, never assume it. `resolved` is filled by semantics with
    // the typedef/tag Decl it binds to (null while unresolved).
    bool             implicit = false;
    Decl*            resolved = nullptr;
};

// ---------------------------------------------------------------------------
// Expressions.
// ---------------------------------------------------------------------------
enum class ExprKind : std::uint8_t {
    IntLit, FloatLit, CharLit, StringLit, Ident,
    Unary, Binary, Assign, Conditional, Comma,
    Call, Member, Subscript, Cast, SizeofExpr, SizeofType, AlignofType,
    CompoundLiteral, InitList, DesignatedInit, GenericSelection, Paren, Error,
};

struct Expr {
    ExprKind         kind = ExprKind::Error;
    std::string_view text;        // literal spelling or identifier / operator
    Expr*            a = nullptr; // operand / lhs / base / callee / cond
    Expr*            b = nullptr; // rhs / index / then
    Expr*            c = nullptr; // else
    Type*            type = nullptr;   // Cast/Sizeof/Alignof/CompoundLiteral
    std::span<Expr*> list;        // Call args / InitList elements
    bool             postfix = false;  // Unary: ++/-- postfix vs prefix
    bool             arrow = false;    // Member: -> vs .
    core::SourceSpan span;
};

// ---------------------------------------------------------------------------
// Statements.
// ---------------------------------------------------------------------------
enum class StmtKind : std::uint8_t {
    Compound, Expr, If, While, DoWhile, For, Switch, Case, Default, Label,
    Goto, Return, Break, Continue, Decl, Empty, Asm, Error,
};

struct Stmt {
    StmtKind         kind = StmtKind::Empty;
    std::span<Stmt*> body;         // Compound block items
    Expr*            expr = nullptr;   // Expr/If cond/While cond/Return value/Switch/Case
    Stmt*            then_s = nullptr; // If/loops: primary sub-statement
    Stmt*            else_s = nullptr; // If else / For: secondary
    Expr*            e2 = nullptr;     // For: condition
    Expr*            e3 = nullptr;     // For: increment
    Stmt*            init = nullptr;   // For: init (decl or expr-stmt)
    Decl*            decl = nullptr;   // Decl statement
    std::string_view name;         // Label/Goto target
    core::SourceSpan span;
};

// ---------------------------------------------------------------------------
// Declarations.
// ---------------------------------------------------------------------------
enum class DeclKind : std::uint8_t {
    TranslationUnit, Var, Function, Typedef, Field, Param, EnumConstant,
    Tag,        // a bare struct/union/enum definition at file scope
    StaticAssert, Empty, Error,
};

enum StorageBits : std::uint32_t {
    SC_typedef=1<<0, SC_extern=1<<1, SC_static=1<<2, SC_auto=1<<3, SC_register=1<<4,
    SC_threadlocal=1<<5, SC_inline=1<<6, SC_noreturn=1<<7,
};

struct Decl {
    DeclKind         kind = DeclKind::Error;
    std::string_view name;
    Type*            type = nullptr;
    Expr*            init = nullptr;     // Var initializer / EnumConstant value / Field bit-width
    Stmt*            body = nullptr;     // Function body (compound)
    std::uint32_t    storage = 0;        // StorageBits
    std::span<Decl*> children;           // TranslationUnit decls / Function params / Tag fields
    std::span<Attr*> attrs;
    bool             is_bitfield = false;
    core::SourceSpan span;
};

}  // namespace cdi::frontend
