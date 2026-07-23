#include "generation/c_printer.h"

namespace cdi::generation {

using cdi::frontend::TypeKind;
using cdi::frontend::TagKind;
using cdi::frontend::ExprKind;
namespace bt = cdi::frontend;

namespace {

std::string quals_prefix(std::uint32_t q) {
    std::string s;
    if (q & bt::Q_const)    s += "const ";
    if (q & bt::Q_volatile) s += "volatile ";
    return s;
}

std::string builtin_spelling(std::uint32_t b) {
    if (b == 0) return "int";                       // no specifier -> implicit int
    std::string s;
    auto add = [&](const char* w) { if (!s.empty()) s += ' '; s += w; };
    if (b & bt::BT_unsigned) add("unsigned");
    if (b & bt::BT_signed)   add("signed");
    if (b & bt::BT_void)     add("void");
    if (b & bt::BT_bool)     add("_Bool");
    if (b & bt::BT_char)     add("char");
    if (b & bt::BT_short)    add("short");
    if (b & bt::BT_longlong) add("long long");
    else if (b & bt::BT_long) add("long");
    if (b & bt::BT_int)      add("int");
    if (b & bt::BT_float16)  add("_Float16");
    if (b & bt::BT_float)    add("float");
    if (b & bt::BT_double)   add("double");
    if (b & bt::BT_complex)  add("_Complex");
    if (s.empty()) s = "int";
    return s;
}

std::string leaf_spelling(const Type* t) {
    switch (t->kind) {
        case TypeKind::Builtin:   return quals_prefix(t->quals) + builtin_spelling(t->builtin);
        case TypeKind::Extension: return quals_prefix(t->quals) + std::string(t->name);
        case TypeKind::Typedef:   return quals_prefix(t->quals) +
                                         (t->name.empty() ? std::string("int") : std::string(t->name));
        case TypeKind::Tag: {
            const char* kw = (t->tag == TagKind::Union) ? "union"
                           : (t->tag == TagKind::Enum)  ? "enum" : "struct";
            std::string n = t->name.empty() ? std::string("cdi_anon") : std::string(t->name);
            return quals_prefix(t->quals) + kw + " " + n;
        }
        default: return "int";
    }
}

std::string join_name(const std::string& base, std::string_view name) {
    if (name.empty()) return base;
    return base + " " + std::string(name);
}

}  // namespace

bool format_const_expr(const Expr* e, std::string& out) {
    if (!e) return false;
    switch (e->kind) {
        case ExprKind::IntLit:
        case ExprKind::CharLit:
            out = std::string(e->text); return true;
        case ExprKind::Ident:
            out = std::string(e->text); return true;   // an enum/macro constant name
        case ExprKind::Paren:
            return format_const_expr(e->a, out);
        case ExprKind::Binary: {
            std::string a, b;
            if (format_const_expr(e->a, a) && format_const_expr(e->b, b)) {
                out = "(" + a + " " + std::string(e->text) + " " + b + ")"; return true;
            }
            return false;
        }
        case ExprKind::Unary: {
            std::string a;
            if (format_const_expr(e->a, a)) { out = std::string(e->text) + a; return true; }
            return false;
        }
        default: return false;
    }
}

std::string format_decl(const Type* t, std::string_view name) {
    if (!t) return join_name("int", name);

    switch (t->kind) {
        case TypeKind::Pointer: {
            std::string star = "*" + quals_prefix(t->quals);
            std::string inner = star + std::string(name);
            // Pointer to array/function needs parentheses: int (*p)[3], int (*fp)(void).
            if (t->inner && (t->inner->kind == TypeKind::Array || t->inner->kind == TypeKind::Function))
                inner = "(" + inner + ")";
            return format_decl(t->inner, inner);
        }
        case TypeKind::Array: {
            std::string sz;
            std::string dim = "[";
            if (t->array_size && format_const_expr(t->array_size, sz)) dim += sz;
            dim += "]";
            return format_decl(t->inner, std::string(name) + dim);
        }
        case TypeKind::Function: {
            std::string params;
            if (t->params.empty()) params = "void";
            else {
                for (std::size_t i = 0; i < t->params.size(); ++i) {
                    if (i) params += ", ";
                    const auto* p = t->params[i];
                    params += format_decl(p->type, p->name);
                }
                if (t->variadic) params += ", ...";
            }
            return format_decl(t->inner, std::string(name) + "(" + params + ")");
        }
        default:
            return join_name(leaf_spelling(t), name);
    }
}

std::string format_type(const Type* t) { return format_decl(t, ""); }

}  // namespace cdi::generation
