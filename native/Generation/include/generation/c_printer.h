// generation/c_printer.h - render AST Types (and constant expressions) back to C source (M7).
//
// PURPOSE
//   The generator's foundation: turn a frontend::Type into a correct C declarator so a stub's
//   prototype, a driver's local, or a global definition reproduces the original signature -
//   pointers, arrays, function pointers, qualifiers, struct/enum tags, and TASKING extension
//   types (printed by name; the harness's compat header neutralises them for a host/gcc build).
//
// WHY A DECLARATOR PRINTER (not just "type + name")
//   C declarators nest inside-out: `int (*fp)(void)`, `char *argv[]`. Concatenating a type
//   string and a name gets these wrong. This prints them correctly by threading the declared
//   name through the recursion and parenthesising where precedence requires.
//
// DEPENDENCIES  Frontend (AST). No compiler logic - spellings are ISO C plus verbatim
//   extension names.

#pragma once

#include "frontend/ast.h"

#include <string>
#include <string_view>

namespace cdi::generation {

using cdi::frontend::Type;
using cdi::frontend::Expr;

// Render a declaration of `name` with type `t` (e.g. format_decl(fnptr, "cb") ->
// "int (*cb)(int)"). If `name` is empty, produces an abstract declarator (for a cast/param).
[[nodiscard]] std::string format_decl(const Type* t, std::string_view name);

// The type alone (abstract declarator), e.g. for a cast or a return type.
[[nodiscard]] std::string format_type(const Type* t);

// Best-effort render of a constant expression (array sizes, enum values). Returns false if the
// expression is not a simple constant this printer handles.
[[nodiscard]] bool format_const_expr(const Expr* e, std::string& out);

}  // namespace cdi::generation
