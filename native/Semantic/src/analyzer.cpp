#include "semantic/analyzer.h"

#include "core/utf8.h"

namespace cdi::semantic {

using cdi::frontend::DeclKind;
using cdi::frontend::TypeKind;
using cdi::frontend::TagKind;
using cdi::frontend::ExprKind;
using cdi::frontend::StmtKind;

const char* to_string(SymbolKind k) noexcept {
    switch (k) {
        case SymbolKind::Variable:     return "variable";
        case SymbolKind::Function:     return "function";
        case SymbolKind::Typedef:      return "typedef";
        case SymbolKind::Struct:       return "struct";
        case SymbolKind::Union:        return "union";
        case SymbolKind::Enum:         return "enum";
        case SymbolKind::EnumConstant: return "enum-constant";
        case SymbolKind::Parameter:    return "parameter";
        case SymbolKind::Field:        return "field";
        case SymbolKind::Label:        return "label";
    }
    return "?";
}

namespace {
constexpr core::DiagCode kSemUnresolved{"CDI-SEMA-0001"};

long long parse_int_lit(std::string_view s) {
    std::size_t i = 0; int base = 10;
    if (s.size() >= 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { base = 16; i = 2; }
    else if (s.size() >= 2 && s[0] == '0' && (s[1] == 'b' || s[1] == 'B')) { base = 2; i = 2; }
    else if (!s.empty() && s[0] == '0') { base = 8; i = 1; }
    unsigned long long v = 0;
    for (; i < s.size(); ++i) {
        char c = s[i]; int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = 10 + (c - 'a');
        else if (c >= 'A' && c <= 'F') d = 10 + (c - 'A');
        else break;   // suffix
        if (d >= base) break;
        v = v * static_cast<unsigned long long>(base) + static_cast<unsigned long long>(d);
    }
    return static_cast<long long>(v);
}

long long parse_char_lit(std::string_view s) {
    std::size_t i = 0; while (i < s.size() && s[i] != '\'') ++i; if (i < s.size()) ++i;
    if (i >= s.size()) return 0;
    if (s[i] == '\\' && i + 1 < s.size()) {
        switch (s[i + 1]) {
            case 'n': return '\n'; case 't': return '\t'; case 'r': return '\r';
            case '0': return 0;    case '\\': return '\\'; case '\'': return '\'';
            default: return static_cast<unsigned char>(s[i + 1]);
        }
    }
    return static_cast<unsigned char>(s[i]);
}
}  // namespace

//------------------------------------------------------------------------------
void Analyzer::note_unresolved(std::string_view name) {
    auto& st = model_->stats();
    ++st.diagnostics;
    if (st.unresolved.size() < 64) st.unresolved.emplace_back(name);
}

void Analyzer::analyze(Decl* tu, SemanticModel& model) {
    model_ = &model;
    if (!tu) return;
    Scope* file = model.file_scope();
    for (Decl* d : tu->children) bind_decl(d, file);
}

//------------------------------------------------------------------------------
Symbol* Analyzer::declare(SymbolKind kind, std::string_view name, Type* type, Decl* decl,
                          Scope* scope) {
    Symbol* s = model_->new_symbol(kind, name);
    s->type = type; s->decl = decl; s->owner = scope;
    if (!name.empty()) {
        // Re-declaration (extern var, function prototype then definition): keep the first,
        // but let a definition upgrade `defined`.
        auto it = scope->ordinary.find(std::string(name));
        if (it != scope->ordinary.end()) { Symbol* prev = it->second; return prev; }
        scope->ordinary.emplace(std::string(name), s);
    }
    return s;
}

void Analyzer::bind_decl(Decl* d, Scope* scope) {
    if (!d) return;
    switch (d->kind) {
        case DeclKind::TranslationUnit:
        case DeclKind::Empty:                 // multi-declarator / block-decl container
            for (Decl* c : d->children) bind_decl(c, scope);
            return;

        case DeclKind::Typedef:
            resolve_type(d->type, scope);
            declare(SymbolKind::Typedef, d->name, d->type, d, scope);
            ++model_->stats().typedefs;
            return;

        case DeclKind::Var: {
            resolve_type(d->type, scope);
            // A prototype (`int foo(int);`) has no body, so the parser tags it Var - but its
            // TYPE is a function, so it is a function DECLARATION. Bind it as one, or calls to
            // it never resolve. (A function POINTER `int (*fp)(int)` has Pointer type -> stays
            // a variable.)
            const bool is_func = d->type && d->type->kind == frontend::TypeKind::Function;
            Symbol* sym = declare(is_func ? SymbolKind::Function : SymbolKind::Variable,
                                  d->name, d->type, d, scope);
            if (is_func) ++model_->stats().functions;
            (void)sym;
            if (d->init) walk_expr(d->init, scope);
            return;
        }
        case DeclKind::Param:
            resolve_type(d->type, scope);
            declare(SymbolKind::Parameter, d->name, d->type, d, scope);
            return;

        case DeclKind::Function: {
            resolve_type(d->type, scope);
            Symbol* fn = declare(SymbolKind::Function, d->name, d->type, d, scope);
            ++model_->stats().functions;
            if (d->body) {
                fn->defined = true;
                fn->decl = d;   // point the symbol at the DEFINITION (not an earlier prototype),
                                // so program analysis can reach the body from the symbol
                Scope* fnscope = model_->new_scope(Scope::Kind::Function, scope);
                for (Decl* p : d->children) bind_decl(p, fnscope);   // parameters
                walk_stmt(d->body, fnscope);
            }
            return;
        }
        case DeclKind::Tag:
            resolve_type(d->type, scope);     // defines / references the tag
            return;

        case DeclKind::EnumConstant:
            // Normally handled inside bind_tag; if standalone, bind with running counter.
            declare(SymbolKind::EnumConstant, d->name, nullptr, d, scope);
            return;

        default:
            return;   // StaticAssert / Field / Error - nothing to bind here
    }
}

//------------------------------------------------------------------------------
void Analyzer::resolve_type(Type* t, Scope* scope) {
    if (!t) return;
    switch (t->kind) {
        case TypeKind::Builtin:
        case TypeKind::Extension:
            return;

        case TypeKind::Typedef: {
            ++model_->stats().type_refs;
            Symbol* s = scope->lookup_ordinary(t->name);
            if (s && s->kind == SymbolKind::Typedef) {
                t->resolved = s->decl;
                ++model_->stats().type_refs_resolved;
            } else {
                // A parser guess (implicit) or a real name whose header is absent: report it,
                // do not fake resolution.
                note_unresolved(t->name);
            }
            return;
        }
        case TypeKind::Tag:
            resolve_tag_reference(t, scope);
            return;

        case TypeKind::Pointer:
            resolve_type(t->inner, scope);
            return;

        case TypeKind::Array:
            resolve_type(t->inner, scope);
            if (t->array_size) walk_expr(t->array_size, scope);
            return;

        case TypeKind::Function:
            resolve_type(t->inner, scope);
            for (Decl* p : t->params) resolve_type(p->type, scope);
            return;
    }
}

Symbol* Analyzer::resolve_tag_reference(Type* t, Scope* scope) {
    ++model_->stats().type_refs;
    if (t->tag_def) {                          // a definition: `struct S { ... }`
        Symbol* sym = bind_tag(t, scope);
        t->resolved = t->tag_def;              // so struct_symbol_of can recover it
        ++model_->stats().type_refs_resolved;
        return sym;
    }
    // A reference: `struct S x;`
    if (t->name.empty()) return nullptr;       // anonymous, no body - nothing to bind
    if (Symbol* s = scope->lookup_tag(t->name)) {
        t->resolved = s->decl;
        ++model_->stats().type_refs_resolved;
        return s;
    }
    // Forward reference to an as-yet-undefined tag: create an incomplete tag symbol. This is
    // valid C (`struct Node* next;` before Node is defined) - count it resolved.
    SymbolKind sk = (t->tag == TagKind::Union) ? SymbolKind::Union
                  : (t->tag == TagKind::Enum)  ? SymbolKind::Enum : SymbolKind::Struct;
    Symbol* sym = model_->new_symbol(sk, t->name);
    sym->owner = scope;
    scope->tags.emplace(std::string(t->name), sym);
    ++model_->stats().type_refs_resolved;
    return sym;
}

Symbol* Analyzer::bind_tag(Type* t, Scope* scope) {
    SymbolKind sk = (t->tag == TagKind::Union) ? SymbolKind::Union
                  : (t->tag == TagKind::Enum)  ? SymbolKind::Enum : SymbolKind::Struct;

    // Reuse a prior forward declaration of the same tag if present.
    Symbol* sym = nullptr;
    if (!t->name.empty()) sym = scope->find_tag_local(t->name);
    if (!sym) {
        sym = model_->new_symbol(sk, t->name);
        sym->owner = scope;
        if (!t->name.empty()) scope->tags.emplace(std::string(t->name), sym);
    }
    sym->defined = true;
    sym->decl = t->tag_def;
    model_->register_tag(t->tag_def, sym);

    Scope* body = model_->new_scope(Scope::Kind::StructBody, scope);
    sym->members = body;

    if (t->tag == TagKind::Enum) {
        long long next = 0;
        for (Decl* c : t->tag_def->children) {
            if (c->kind != DeclKind::EnumConstant) continue;
            long long val = next;
            if (c->init) { bool ok = false; long long v = eval_const(c->init, scope, ok); if (ok) val = v; }
            Symbol* ec = model_->new_symbol(SymbolKind::EnumConstant, c->name);
            ec->owner = scope; ec->const_value = val; ec->has_const_value = true; ec->decl = c;
            // Enum constants live in the ENCLOSING ordinary namespace...
            if (!c->name.empty()) scope->ordinary.emplace(std::string(c->name), ec);
            // ...and are also recorded on the enum tag so consumers (e.g. the test-strategy
            // engine) can enumerate an enum's members.
            body->members_in_order.push_back(ec);
            if (!c->name.empty()) body->ordinary.emplace(std::string(c->name), ec);
            next = val + 1;
        }
    } else {
        for (Decl* f : t->tag_def->children) {
            if (f->kind != DeclKind::Field) continue;
            resolve_type(f->type, scope);
            Symbol* fs = model_->new_symbol(SymbolKind::Field, f->name);
            fs->owner = body; fs->type = f->type; fs->decl = f;
            body->members_in_order.push_back(fs);
            if (!f->name.empty()) {
                body->ordinary.emplace(std::string(f->name), fs);
            } else if (Symbol* inner = struct_symbol_of(f->type); inner && inner->members) {
                // C11 anonymous struct/union member: its fields are accessed directly on the
                // enclosing object, so inject them into this scope.
                for (const auto& [n, msym] : inner->members->ordinary)
                    body->ordinary.emplace(n, msym);
            }
        }
    }
    ++model_->stats().tags;
    return sym;
}

//------------------------------------------------------------------------------
void Analyzer::walk_stmt(Stmt* s, Scope* scope) {
    if (!s) return;
    switch (s->kind) {
        case StmtKind::Compound: {
            Scope* bs = model_->new_scope(Scope::Kind::Block, scope);
            for (Stmt* it : s->body) walk_stmt(it, bs);
            return;
        }
        case StmtKind::Decl:
            if (s->decl) for (Decl* c : s->decl->children) bind_decl(c, scope);
            return;
        case StmtKind::Expr:
            walk_expr(s->expr, scope);
            return;
        case StmtKind::If:
            walk_expr(s->expr, scope); walk_stmt(s->then_s, scope); walk_stmt(s->else_s, scope);
            return;
        case StmtKind::While:
        case StmtKind::DoWhile:
        case StmtKind::Switch:
            walk_expr(s->expr, scope); walk_stmt(s->then_s, scope);
            return;
        case StmtKind::For: {
            Scope* fs = model_->new_scope(Scope::Kind::Block, scope);
            walk_stmt(s->init, fs);
            walk_expr(s->e2, fs); walk_expr(s->e3, fs);
            walk_stmt(s->then_s, fs);
            return;
        }
        case StmtKind::Case:
            walk_expr(s->expr, scope); walk_stmt(s->then_s, scope);
            return;
        case StmtKind::Default:
        case StmtKind::Label:
            walk_stmt(s->then_s, scope);
            return;
        case StmtKind::Return:
            walk_expr(s->expr, scope);
            return;
        default:
            return;
    }
}

//------------------------------------------------------------------------------
void Analyzer::walk_expr(Expr* e, Scope* scope) {
    if (!e) return;
    switch (e->kind) {
        case ExprKind::Ident: {
            ++model_->stats().idents;
            if (Symbol* s = scope->lookup_ordinary(e->text)) {
                model_->bind_ref(e, s);
                ++model_->stats().idents_resolved;
            } else {
                note_unresolved(e->text);
            }
            return;
        }
        case ExprKind::Call: {
            walk_expr(e->a, scope);
            for (Expr* arg : e->list) walk_expr(arg, scope);
            ++model_->stats().calls;
            if (e->a && e->a->kind == ExprKind::Ident) {
                if (Symbol* s = model_->ref_of(e->a); s && s->kind == SymbolKind::Function)
                    ++model_->stats().calls_resolved;
            }
            return;
        }
        case ExprKind::Member: {
            walk_expr(e->a, scope);
            ++model_->stats().members;
            Type* bt = type_of(e->a, scope);
            if (Symbol* st = struct_symbol_of(bt); st && st->members) {
                if (Symbol* f = st->members->find_ordinary_local(e->text)) {
                    model_->bind_ref(e, f);
                    ++model_->stats().members_resolved;
                    return;
                }
            }
            if (!e->text.empty()) note_unresolved(e->text);
            return;
        }
        case ExprKind::Subscript:
        case ExprKind::Binary:
        case ExprKind::Assign:
        case ExprKind::Comma:
            walk_expr(e->a, scope); walk_expr(e->b, scope);
            return;
        case ExprKind::Conditional:
            walk_expr(e->a, scope); walk_expr(e->b, scope); walk_expr(e->c, scope);
            return;
        case ExprKind::Unary:
        case ExprKind::Paren:
        case ExprKind::SizeofExpr:
            walk_expr(e->a, scope);
            return;
        case ExprKind::Cast:
        case ExprKind::CompoundLiteral:
            resolve_type(e->type, scope); walk_expr(e->a, scope);
            return;
        case ExprKind::SizeofType:
        case ExprKind::AlignofType:
            resolve_type(e->type, scope);
            return;
        case ExprKind::InitList:
            for (Expr* el : e->list) walk_expr(el, scope);
            return;
        default:
            return;   // literals, etc.
    }
}

//------------------------------------------------------------------------------
Type* Analyzer::strip_to_named(Type* t) {
    int guard = 0;
    while (t && ++guard < 64) {
        if (t->kind == TypeKind::Typedef && t->resolved && t->resolved->type) { t = t->resolved->type; continue; }
        if (t->kind == TypeKind::Pointer) { t = t->inner; continue; }
        break;
    }
    return t;
}

Symbol* Analyzer::struct_symbol_of(Type* t) {
    t = strip_to_named(t);
    if (!t || t->kind != TypeKind::Tag) return nullptr;
    // A Tag reference stores its target in `resolved`; a Tag definition is keyed by tag_def.
    const Decl* key = t->resolved ? t->resolved : t->tag_def;
    return key ? model_->tag_of_decl(key) : nullptr;
}

Type* Analyzer::type_of(Expr* e, Scope* scope) {
    if (!e) return nullptr;
    switch (e->kind) {
        case ExprKind::Ident: {
            Symbol* s = model_->ref_of(e);
            if (!s) s = scope->lookup_ordinary(e->text);
            return s ? s->type : nullptr;
        }
        case ExprKind::Paren:   return type_of(e->a, scope);
        case ExprKind::Cast:    return e->type;
        case ExprKind::Member: {
            Type* bt = type_of(e->a, scope);
            if (Symbol* st = struct_symbol_of(bt); st && st->members)
                if (Symbol* f = st->members->find_ordinary_local(e->text)) return f->type;
            return nullptr;
        }
        case ExprKind::Unary:
            if (e->text == "*") { Type* a = strip_to_named(type_of(e->a, scope)); (void)a; }
            return nullptr;
        case ExprKind::Subscript: {
            Type* a = type_of(e->a, scope);
            if (a && (a->kind == TypeKind::Array || a->kind == TypeKind::Pointer)) return a->inner;
            return nullptr;
        }
        case ExprKind::Call: {
            Type* c = type_of(e->a, scope);
            if (c && c->kind == TypeKind::Function) return c->inner;
            return nullptr;
        }
        default:
            return nullptr;
    }
}

//------------------------------------------------------------------------------
long long Analyzer::eval_const(Expr* e, Scope* scope, bool& ok) {
    if (!e) { ok = false; return 0; }
    switch (e->kind) {
        case ExprKind::IntLit:  ok = true; return parse_int_lit(e->text);
        case ExprKind::CharLit: ok = true; return parse_char_lit(e->text);
        case ExprKind::Paren:   return eval_const(e->a, scope, ok);
        case ExprKind::Ident: {
            if (Symbol* s = scope->lookup_ordinary(e->text); s && s->has_const_value) { ok = true; return s->const_value; }
            ok = false; return 0;
        }
        case ExprKind::Unary: {
            bool o = false; long long v = eval_const(e->a, scope, o); ok = o;
            if (!o) return 0;
            if (e->text == "-") return -v;
            if (e->text == "~") return ~v;
            if (e->text == "!") return !v;
            if (e->text == "+") return v;
            ok = false; return 0;
        }
        case ExprKind::Binary: {
            bool oa = false, ob = false;
            long long a = eval_const(e->a, scope, oa), b = eval_const(e->b, scope, ob);
            if (!oa || !ob) { ok = false; return 0; }
            ok = true;
            std::string_view op = e->text;
            if (op == "+") return a + b;   if (op == "-") return a - b;
            if (op == "*") return a * b;   if (op == "/") return b ? a / b : 0;
            if (op == "%") return b ? a % b : 0;
            if (op == "<<") return a << (b & 63); if (op == ">>") return a >> (b & 63);
            if (op == "&") return a & b;   if (op == "|") return a | b;   if (op == "^") return a ^ b;
            if (op == "<") return a < b;   if (op == ">") return a > b;
            if (op == "<=") return a <= b; if (op == ">=") return a >= b;
            if (op == "==") return a == b; if (op == "!=") return a != b;
            if (op == "&&") return a && b; if (op == "||") return a || b;
            ok = false; return 0;
        }
        case ExprKind::Conditional: {
            bool oc = false; long long c = eval_const(e->a, scope, oc);
            if (!oc) { ok = false; return 0; }
            return c ? eval_const(e->b, scope, ok) : eval_const(e->c, scope, ok);
        }
        default:
            ok = false; return 0;
    }
}

}  // namespace cdi::semantic
