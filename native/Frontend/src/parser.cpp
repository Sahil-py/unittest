#include "frontend/parser.h"

#include "core/utf8.h"

#include <array>
#include <cstring>

namespace cdi::frontend {

const char* to_string(FailKind k) noexcept {
    switch (k) {
        case FailKind::UnsupportedGrammar:   return "unsupported-grammar";
        case FailKind::UnsupportedExtension: return "unsupported-extension";
        case FailKind::UnsupportedAttribute: return "unsupported-attribute";
        case FailKind::ParserBug:            return "parser-bug";
        case FailKind::PreprocessorIssue:    return "preprocessor-issue";
    }
    return "?";
}

namespace {

// ISO C keywords (C17 + common C11 spellings). TASKING `__` keywords are NOT here - they
// arrive through the profile, keeping the parser compiler-independent.
bool is_c_keyword(std::string_view s) {
    static const std::unordered_set<std::string_view> kw = {
        "auto","break","case","char","const","continue","default","do","double","else","enum",
        "extern","float","for","goto","if","inline","int","long","register","restrict","return",
        "short","signed","sizeof","static","struct","switch","typedef","union","unsigned","void",
        "volatile","while","_Bool","_Complex","_Imaginary","_Atomic","_Alignas","_Alignof",
        "_Generic","_Noreturn","_Static_assert","_Thread_local","__thread",
    };
    return kw.count(s) != 0;
}

bool number_is_float(std::string_view s) {
    const bool hex = s.size() > 1 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X');
    for (char c : s) {
        if (c == '.') return true;
        if (hex) { if (c == 'p' || c == 'P') return true; }
        else     { if (c == 'e' || c == 'E') return true; }
    }
    // decimal float suffix f/F (hex 'f' is a digit, so only for non-hex)
    if (!hex && !s.empty()) { char b = s.back(); if (b == 'f' || b == 'F') return true; }
    return false;
}

}  // namespace

Parser::Parser(std::span<const Token> tokens, const profile::CompilerProfile* profile,
               core::Arena& arena, core::DiagnosticSink& diags)
    : toks_(tokens), profile_(profile), arena_(arena), diags_(diags) {
    typedef_scopes_.emplace_back();   // file scope
}

//------------------------------------------------------------------------------
const Token& Parser::peek(std::size_t n) const noexcept {
    std::size_t i = pos_ + n;
    if (i >= toks_.size()) i = toks_.size() - 1;   // last is EOF
    return toks_[i];
}
bool Parser::accept_punct(std::string_view p) noexcept { if (is_punct(p)) { advance(); return true; } return false; }
bool Parser::is_kw(std::string_view k) const noexcept {
    return tok().kind == TokenKind::Identifier && tok().text == k && is_c_keyword(k);
}
bool Parser::accept_kw(std::string_view k) noexcept { if (is_kw(k)) { advance(); return true; } return false; }
bool Parser::is_ident() const noexcept {
    return tok().kind == TokenKind::Identifier && !is_c_keyword(tok().text);
}

//------------------------------------------------------------------------------
template <typename T> std::span<T*> Parser::commit(std::vector<T*>& v) {
    if (v.empty()) return {};
    std::span<T*> out = arena_.allocate_array<T*>(v.size());
    for (std::size_t i = 0; i < v.size(); ++i) out[i] = v[i];
    return out;
}
template std::span<Decl*> Parser::commit(std::vector<Decl*>&);
template std::span<Stmt*> Parser::commit(std::vector<Stmt*>&);
template std::span<Expr*> Parser::commit(std::vector<Expr*>&);
template std::span<Attr*> Parser::commit(std::vector<Attr*>&);

Expr* Parser::new_expr(ExprKind k) { Expr* e = arena_.create<Expr>(); e->kind = k; e->span = tok().span; return e; }
Stmt* Parser::new_stmt(StmtKind k) { Stmt* s = arena_.create<Stmt>(); s->kind = k; s->span = tok().span; return s; }
Decl* Parser::new_decl(DeclKind k) { Decl* d = arena_.create<Decl>(); d->kind = k; d->span = tok().span; return d; }

void Parser::finish_decl_span(Decl* d, std::size_t first_tok) const noexcept {
    if (d == nullptr || first_tok >= toks_.size()) return;
    const core::SourceSpan& start = toks_[first_tok].span;
    // The last token CONSUMED, which is the one before the current position. At pos_ == 0 nothing
    // has been consumed and there is nothing to extend to.
    const std::size_t last_tok = (pos_ > first_tok && pos_ > 0) ? pos_ - 1 : first_tok;
    const core::SourceSpan& end = toks_[last_tok].span;

    // Only ever widen, and only within one file. A declaration spanning two FileIds means a macro
    // or include boundary is involved, and guessing a byte range across that would be worse than
    // leaving the original span alone.
    if (start.file != end.file || start.file != d->span.file) return;
    if (end.byte_end <= start.byte_start) return;

    d->span.byte_start = start.byte_start;
    d->span.byte_end   = end.byte_end;
}
Type* Parser::new_type(TypeKind k) { Type* t = arena_.create<Type>(); t->kind = k; t->span = tok().span; return t; }
Attr* Parser::new_attr(std::string_view n) { Attr* a = arena_.create<Attr>(); a->name = n; a->span = tok().span; return a; }

void Parser::push_scope() { typedef_scopes_.emplace_back(); }
void Parser::pop_scope()  { if (typedef_scopes_.size() > 1) typedef_scopes_.pop_back(); }
void Parser::register_typedef(std::string_view name) {
    if (!name.empty()) typedef_scopes_.back().insert(std::string(name));
}
bool Parser::is_typedef_name(std::string_view name) const {
    for (auto it = typedef_scopes_.rbegin(); it != typedef_scopes_.rend(); ++it)
        if (it->count(std::string(name))) return true;
    return false;
}

//------------------------------------------------------------------------------
void Parser::fail(FailKind kind, std::string msg) {
    if (panic_) return;   // one failure per recovery window
    panic_ = true;
    ParseFailure f;
    f.kind = kind;
    f.message = std::move(msg);
    f.near_text = tok().text;
    f.span = tok().span;

    // Refine the classification from the offending token, so the corpus report attributes a
    // failure to its real root cause rather than a blanket "unsupported grammar".
    if (tok().kind == TokenKind::Identifier && profile_) {
        std::string_view s = tok().text;
        if (s == "__attribute__") f.kind = FailKind::UnsupportedAttribute;
        else if (const auto* k = profile_->find_keyword(s)) {
            f.kind = (k->kind == profile::KeywordKind::Attribute)
                         ? FailKind::UnsupportedAttribute : FailKind::UnsupportedExtension;
        } else if (profile_->find_attribute(s)) {
            f.kind = FailKind::UnsupportedAttribute;
        }
    }
    failures_.push_back(std::move(f));
}

void Parser::sync_to_declaration() {
    // Skip to just past the next ';' at brace depth 0, or past a balanced top-level '}' - but STOP
    // EARLY at anything that starts a new declaration.
    //
    // Skipping blindly to the next ';' is wrong whenever the unparsed construct has no ';' of its
    // own: the next ';' then belongs to the FOLLOWING declaration, and recovery consumes it whole.
    //
    // Measured on the FreeRTOS MSVC-MingW port. `portmacro.h:175` has an MSVC extension at file
    // scope inside `#ifndef __GNUC__`:
    //
    //     __pragma( warning( disable:4211 ) )
    //
    // It has no ';', so recovery ran to the ';' ending `void vPortGenerateSimulatedInterrupt(
    // uint32_t );` seventeen lines later and swallowed that declaration. Every call to it was then
    // unresolvable, un-stubbable, and invisible - a valid declaration lost to an unrelated
    // construct we simply do not model yet.
    //
    // The blast radius of an unknown construct should be the construct, not everything up to the
    // next semicolon. Stopping BEFORE a declaration start (never consuming it) bounds it.
    const std::size_t start = pos_;
    int depth = 0;
    while (!at_end()) {
        if (is_punct("{")) { ++depth; advance(); continue; }
        if (is_punct("}")) {
            if (depth > 0) { --depth; advance(); if (depth == 0) break; continue; }
            advance();   // a stray '}': step over and resync
            break;
        }
        if (is_punct(";") && depth == 0) { advance(); break; }

        // At top level, past the token that failed: a declaration start is where the NEXT
        // declaration begins. Stop here and leave it unconsumed for the caller to parse.
        // `pos_ > start` guarantees at least one token is consumed per recovery, so the caller
        // cannot loop forever on the same position.
        // At top level, past the token that failed: a declaration start is where the NEXT
        // declaration begins. Stop here and leave it unconsumed for the caller to parse.
        // `pos_ > start` guarantees at least one token is consumed per recovery, so the caller
        // cannot loop forever on the same position.
        if (depth == 0 && pos_ > start && starts_declaration()) break;

        advance();
    }
    panic_ = false;
    ++stats_.recoveries;
}

//------------------------------------------------------------------------------
// Extension recognition via the profile (the ONLY door for compiler-specific syntax).
//------------------------------------------------------------------------------
const profile::KeywordInfo* Parser::ext_keyword() const {
    if (tok().kind != TokenKind::Identifier || !profile_) return nullptr;
    return profile_->find_keyword(tok().text);
}

void Parser::skip_balanced_parens() {
    if (!is_punct("(")) return;
    int depth = 0;
    do {
        if (is_punct("(")) ++depth;
        else if (is_punct(")")) --depth;
        advance();
    } while (depth > 0 && !at_end());
}

void Parser::skip_asm() {
    advance();                        // __asm / asm
    if (accept_kw("volatile")) {}
    if (is_punct("(")) skip_balanced_parens();
    else { while (!at_end() && !is_punct(";") && !is_punct("}")) advance(); }
}

bool Parser::parse_gnu_attribute(std::vector<Attr*>& out) {
    // __attribute__ ( ( list ) ) - consume the whole thing; record each attribute's name.
    advance();                        // __attribute__
    if (!is_punct("(")) return true;
    advance();                        // outer (
    if (!accept_punct("(")) { return true; }   // inner (
    while (!at_end() && !is_punct(")")) {
        if (tok().kind == TokenKind::Identifier) {
            Attr* a = new_attr(tok().text);
            advance();
            if (is_punct("(")) {      // attribute arguments: record raw, skip
                skip_balanced_parens();
            }
            out.push_back(a);
        } else {
            advance();
        }
        accept_punct(",");
    }
    accept_punct(")");                // inner )
    accept_punct(")");                // outer )
    return true;
}

// Consume ALL leading attribute-specifiers and TASKING extension qualifiers, folding them
// into `out`. Returns true if it consumed anything.
bool Parser::parse_attribute_specifiers(std::vector<Attr*>& out) {
    bool any = false;
    for (;;) {
        if (tok().kind != TokenKind::Identifier) break;
        std::string_view t = tok().text;

        if (t == "__attribute__") { parse_gnu_attribute(out); any = true; continue; }
        if (t == "_Pragma") {   // C99 _Pragma("...") operator in declaration/statement position
            advance(); if (is_punct("(")) skip_balanced_parens(); any = true; continue;
        }
        // Bare GNU attribute shorthand: `__noreturn__`, `__used__`, ... (name wrapped in __).
        // Only the __x__ form is treated as a bare attribute, so ordinary identifiers that
        // happen to share an attribute's name are never swallowed.
        if (t.size() > 4 && t.substr(0, 2) == "__" && t.substr(t.size() - 2) == "__" &&
            profile_ && profile_->find_attribute(t)) {
            Attr* a = new_attr(t); advance();
            if (is_punct("(")) skip_balanced_parens();
            out.push_back(a); any = true; continue;
        }
        if (t == "__asm" || t == "__asm__") {
            // Declarator-level asm label: __asm("sym"). Consume.
            std::size_t save = pos_; advance();
            if (is_punct("(")) { skip_balanced_parens(); any = true; continue; }
            pos_ = save; break;
        }
        if (t == "__extension__") { advance(); any = true; continue; }

        const profile::KeywordInfo* k = ext_keyword();
        if (!k) break;
        using KK = profile::KeywordKind;
        // Storage/type/function qualifiers and attribute keywords are consumed as metadata.
        if (k->kind == KK::StorageQualifier || k->kind == KK::TypeQualifier ||
            k->kind == KK::FunctionQualifier || k->kind == KK::Attribute) {
            Attr* a = new_attr(t);
            advance();
            if (k->takes_paren_arg && is_punct("(")) skip_balanced_parens();
            out.push_back(a);
            any = true;
            continue;
        }
        break;   // an extension TYPE keyword is handled by declaration_specifiers, not here
    }
    return any;
}

//------------------------------------------------------------------------------
Decl* Parser::parse_translation_unit() {
    Decl* tu = new_decl(DeclKind::TranslationUnit);
    std::vector<Decl*> decls;
    while (!at_end()) {
        std::size_t before = pos_;
        Decl* d = external_declaration();
        if (panic_) { sync_to_declaration(); }
        else if (d) { decls.push_back(d); ++stats_.external_decls; }
        if (pos_ == before) advance();   // guarantee forward progress
    }
    tu->children = commit(decls);
    return tu;
}

//------------------------------------------------------------------------------
bool Parser::is_type_start_at(const Token& t) const {
    if (t.kind != TokenKind::Identifier) return false;
    std::string_view s = t.text;
    if (is_c_keyword(s)) {
        static const std::unordered_set<std::string_view> typekw = {
            "void","char","short","int","long","float","double","signed","unsigned",
            "_Bool","_Complex","_Imaginary","struct","union","enum","const","volatile",
            "restrict","_Atomic",
        };
        return typekw.count(s) != 0;
    }
    if (is_typedef_name(s)) return true;
    if (profile_) {
        if (const auto* k = profile_->find_keyword(s))
            return k->kind == profile::KeywordKind::TypeKeyword ||
                   k->kind == profile::KeywordKind::TypeQualifier;
    }
    return false;
}

bool Parser::starts_declaration() const {
    const Token& t = tok();
    if (t.kind != TokenKind::Identifier) return false;
    std::string_view s = t.text;
    static const std::unordered_set<std::string_view> declkw = {
        "typedef","extern","static","auto","register","_Thread_local","__thread","inline",
        "_Noreturn","const","volatile","restrict","_Atomic","void","char","short","int","long",
        "float","double","signed","unsigned","_Bool","_Complex","_Imaginary","struct","union",
        "enum","_Alignas","_Static_assert",
    };
    if (declkw.count(s)) return true;
    if (s == "__attribute__" || s == "__extension__") return true;
    if (is_typedef_name(s)) return true;
    if (profile_) {
        if (const auto* k = profile_->find_keyword(s)) {
            using KK = profile::KeywordKind;
            return k->kind == KK::TypeKeyword || k->kind == KK::TypeQualifier ||
                   k->kind == KK::StorageQualifier || k->kind == KK::FunctionQualifier ||
                   k->kind == KK::Attribute;
        }
    }
    return false;
}

//------------------------------------------------------------------------------
Type* Parser::type_from_spec(const DeclSpec& spec) {
    Type* t;
    if (spec.base) { t = spec.base; }
    else { t = new_type(TypeKind::Builtin); t->builtin = spec.builtin; }
    t->quals |= spec.quals;
    if (!spec.attrs.empty()) {
        std::vector<Attr*> a(spec.attrs.begin(), spec.attrs.end());
        t->attrs = commit(a);
    }
    return t;
}

bool Parser::declaration_specifiers(DeclSpec& spec, bool decl_context) {
    bool any = false;
    int long_count = 0;
    for (;;) {
        if (panic_) return any;
        if (parse_attribute_specifiers(spec.attrs)) { any = true; continue; }

        const Token& t = tok();
        if (t.kind != TokenKind::Identifier) break;
        std::string_view s = t.text;

        // Storage class / function specifiers.
        if (s == "typedef")       { spec.storage |= SC_typedef; advance(); any = true; continue; }
        if (s == "extern")        { spec.storage |= SC_extern; advance(); any = true; continue; }
        if (s == "static")        { spec.storage |= SC_static; advance(); any = true; continue; }
        if (s == "auto")          { spec.storage |= SC_auto; advance(); any = true; continue; }
        if (s == "register")      { spec.storage |= SC_register; advance(); any = true; continue; }
        if (s == "_Thread_local" || s == "__thread") { spec.storage |= SC_threadlocal; advance(); any = true; continue; }
        if (s == "inline")        { spec.storage |= SC_inline; advance(); any = true; continue; }
        if (s == "_Noreturn")     { spec.storage |= SC_noreturn; advance(); any = true; continue; }

        // Qualifiers.
        if (s == "const")    { spec.quals |= Q_const; advance(); any = true; continue; }
        if (s == "volatile") { spec.quals |= Q_volatile; advance(); any = true; continue; }
        if (s == "restrict") { spec.quals |= Q_restrict; advance(); any = true; continue; }
        if (s == "_Atomic") {
            // _Atomic ( type-name ) is a type-specifier; bare _Atomic is a qualifier.
            if (peek(1).is_punct("(") && !spec.has_type_specifier) {
                advance(); advance();                 // _Atomic (
                Type* inner = type_name();
                accept_punct(")");
                spec.base = inner; spec.has_type_specifier = true; any = true; continue;
            }
            spec.quals |= Q_atomic; advance(); any = true; continue;
        }
        if (s == "_Alignas") { advance(); if (is_punct("(")) skip_balanced_parens(); any = true; continue; }

        // Builtin type-specifiers.
        if (s == "void")   { spec.builtin |= BT_void;   spec.has_type_specifier = true; advance(); any = true; continue; }
        if (s == "char")   { spec.builtin |= BT_char;   spec.has_type_specifier = true; advance(); any = true; continue; }
        if (s == "short")  { spec.builtin |= BT_short;  spec.has_type_specifier = true; advance(); any = true; continue; }
        if (s == "int")    { spec.builtin |= BT_int;    spec.has_type_specifier = true; advance(); any = true; continue; }
        if (s == "long")   { long_count++; spec.builtin |= (long_count >= 2 ? BT_longlong : BT_long); spec.has_type_specifier = true; advance(); any = true; continue; }
        if (s == "float")  { spec.builtin |= BT_float;  spec.has_type_specifier = true; advance(); any = true; continue; }
        if (s == "double") { spec.builtin |= BT_double; spec.has_type_specifier = true; advance(); any = true; continue; }
        if (s == "signed") { spec.builtin |= BT_signed; spec.has_type_specifier = true; advance(); any = true; continue; }
        if (s == "unsigned"){ spec.builtin |= BT_unsigned; spec.has_type_specifier = true; advance(); any = true; continue; }
        if (s == "_Bool")  { spec.builtin |= BT_bool;   spec.has_type_specifier = true; advance(); any = true; continue; }
        if (s == "_Complex"){ spec.builtin |= BT_complex; spec.has_type_specifier = true; advance(); any = true; continue; }
        if (s == "_Imaginary"){ spec.builtin |= BT_imaginary; spec.has_type_specifier = true; advance(); any = true; continue; }

        if (s == "struct") { spec.base = parse_struct_or_union(TagKind::Struct); spec.has_type_specifier = true; any = true; if (panic_) return any; continue; }
        if (s == "union")  { spec.base = parse_struct_or_union(TagKind::Union);  spec.has_type_specifier = true; any = true; if (panic_) return any; continue; }
        if (s == "enum")   { spec.base = parse_enum(); spec.has_type_specifier = true; any = true; if (panic_) return any; continue; }

        // Extension type keyword (e.g. __fract, __packb, _Float16).
        if (profile_) {
            if (const auto* k = profile_->find_keyword(s); k && k->kind == profile::KeywordKind::TypeKeyword) {
                if (!spec.has_type_specifier) {
                    Type* et = new_type(TypeKind::Extension); et->name = s;
                    if (s == "_Float16") et->builtin = BT_float16;
                    spec.base = et; spec.has_type_specifier = true; advance(); any = true; continue;
                }
                // e.g. `unsigned __packb`: fold as extension marker but keep going.
                advance(); any = true; continue;
            }
        }

        // typedef-name: only when no type-specifier is present yet. In an unambiguous
        // declaration context, an UNKNOWN identifier followed by a declarator is taken as an
        // implicit type (a type whose header was not provided) - this is what makes the
        // parser robust to incomplete include sets (e.g. `const uint32 Para[]` with no
        // <Platform_Types.h>).
        if (!spec.has_type_specifier && !spec.base) {
            const bool known_td = is_typedef_name(s);
            bool implicit = false;
            if (!known_td && decl_context) {
                const Token& n = peek(1);
                implicit = (n.kind == TokenKind::Identifier && !is_c_keyword(n.text)) ||
                           n.is_punct("*") || n.is_punct("[") || n.is_punct("(");
            }
            if (known_td || implicit) {
                Type* td = new_type(TypeKind::Typedef); td->name = s;
                td->implicit = implicit;   // a parser guess: semantics must resolve or diagnose
                spec.base = td; spec.has_type_specifier = true;
                if (implicit) register_typedef(s);
                advance(); any = true; continue;
            }
        }
        break;   // not a declaration specifier
    }
    return any;
}

//------------------------------------------------------------------------------
Type* Parser::parse_struct_or_union(TagKind kind) {
    Type* ty = new_type(TypeKind::Tag);
    ty->tag = kind;
    advance();                                  // struct / union
    std::vector<Attr*> attrs;
    parse_attribute_specifiers(attrs);          // struct __packed__ / __attribute__
    if (is_ident()) { ty->name = tok().text; advance(); }
    parse_attribute_specifiers(attrs);
    if (!attrs.empty()) ty->attrs = commit(attrs);

    if (!is_punct("{")) return ty;              // a reference, not a definition
    advance();                                  // {
    Decl* def = new_decl(DeclKind::Tag);
    def->name = ty->name;
    std::vector<Decl*> fields;
    push_scope();
    while (!at_end() && !is_punct("}")) {
        std::size_t before = pos_;
        // _Static_assert inside a struct (C11).
        if (is_kw("_Static_assert")) { advance(); if (is_punct("(")) skip_balanced_parens(); accept_punct(";"); continue; }
        DeclSpec spec;
        if (!declaration_specifiers(spec, /*decl_context=*/true)) {
            if (pos_ == before) advance(); accept_punct(";"); continue;
        }
        Type* base = type_from_spec(spec);
        if (accept_punct(";")) {                // anonymous member (struct/union)
            Decl* f = new_decl(DeclKind::Field); f->type = base; fields.push_back(f); continue;
        }
        for (;;) {
            Declarator d = declarator(base, true);
            Decl* f = new_decl(DeclKind::Field);
            f->name = d.name; f->type = d.type;
            if (accept_punct(":")) { f->is_bitfield = true; f->init = conditional_expr(); }
            std::vector<Attr*> fa; parse_attribute_specifiers(fa); if (!fa.empty()) f->attrs = commit(fa);
            fields.push_back(f);
            if (panic_) { panic_ = false; break; }
            if (accept_punct(",")) continue;
            break;
        }
        accept_punct(";");
        if (pos_ == before) advance();          // progress guarantee
    }
    pop_scope();
    accept_punct("}");
    parse_attribute_specifiers(attrs);
    def->children = commit(fields);
    ty->tag_def = def;
    return ty;
}

Type* Parser::parse_enum() {
    Type* ty = new_type(TypeKind::Tag);
    ty->tag = TagKind::Enum;
    advance();                                  // enum
    std::vector<Attr*> attrs; parse_attribute_specifiers(attrs);
    if (is_ident()) { ty->name = tok().text; advance(); }
    if (!is_punct("{")) return ty;
    advance();
    Decl* def = new_decl(DeclKind::Tag); def->name = ty->name; def->type = ty;
    std::vector<Decl*> consts;
    while (!at_end() && !is_punct("}")) {
        if (is_ident()) {
            Decl* c = new_decl(DeclKind::EnumConstant); c->name = tok().text; advance();
            if (accept_punct("=")) c->init = conditional_expr();
            consts.push_back(c);
        } else { advance(); }
        if (!accept_punct(",")) break;
    }
    accept_punct("}");
    def->children = commit(consts);
    ty->tag_def = def;
    return ty;
}

//------------------------------------------------------------------------------
Parser::Declarator Parser::declarator(Type* base, bool allow_abstract) {
    // Pointers wrap outermost; we build them then let the direct-declarator wrap the base.
    Type* t = base;
    while (is_punct("*")) {
        advance();
        Type* p = new_type(TypeKind::Pointer);
        // qualifiers / attributes after '*'
        std::vector<Attr*> pa;
        for (;;) {
            if (accept_kw("const")) { p->quals |= Q_const; continue; }
            if (accept_kw("volatile")) { p->quals |= Q_volatile; continue; }
            if (accept_kw("restrict")) { p->quals |= Q_restrict; continue; }
            if (accept_kw("_Atomic")) { p->quals |= Q_atomic; continue; }
            if (parse_attribute_specifiers(pa)) continue;
            break;
        }
        if (!pa.empty()) p->attrs = commit(pa);
        p->inner = t;
        t = p;
    }
    std::string_view name;
    Type* full = direct_declarator_suffix(t, name, allow_abstract);
    Declarator d; d.name = name; d.type = full; d.span = tok().span;
    return d;
}

Type* Parser::direct_declarator_suffix(Type* base, std::string_view& name, bool allow_abstract) {
    // The array/function suffixes here wrap `b` outermost-last, i.e. left-to-right onto the base.
    auto apply_suffixes = [&](Type* b) -> Type* {
        for (;;) {
            if (is_punct("[")) {
                advance();
                Type* arr = new_type(TypeKind::Array);
                while (accept_kw("static") || accept_kw("const") || accept_kw("volatile") ||
                       accept_kw("restrict")) {}
                if (!is_punct("]")) arr->array_size = assignment_expr();
                accept_punct("]");
                arr->inner = b;
                b = arr;
                continue;
            }
            if (is_punct("(")) {
                advance();
                Type* fn = new_type(TypeKind::Function);
                bool variadic = false;
                fn->params = parameter_list(variadic);
                fn->variadic = variadic;
                fn->inner = b;
                b = fn;
                accept_punct(")");
                continue;
            }
            break;
        }
        return b;
    };

    // Grouped declarator: '(' declarator ')'  vs  function params. Decide by peeking: a '*',
    // a nested '(', or a plain (non-type) identifier after '(' means a grouped declarator;
    // otherwise the '(' opens a parameter list.
    if (is_punct("(")) {
        bool grouped = false;
        {
            const Token& p1 = peek(1);
            if (p1.is_punct("*")) grouped = true;
            else if (p1.kind == TokenKind::Identifier && !is_c_keyword(p1.text) &&
                     !is_typedef_name(p1.text)) grouped = true;   // a plain name -> grouped
            else if (p1.is_punct("(")) grouped = true;
        }
        if (grouped) {
            advance();                          // (
            // A parenthesised declarator groups more tightly than the pointers INSIDE it, but the
            // array/function suffixes that FOLLOW the group bind tighter than those pointers - e.g.
            // in `T (*p)(void)`, `p` is a pointer to function(void) returning T, NOT a function
            // returning T*. So parse the inner declarator against a placeholder leaf, apply the
            // trailing suffixes to `base`, then rebind the placeholder to that suffix-wrapped type.
            Type* placeholder = new_type(base ? base->kind : TypeKind::Builtin);
            Declarator d = declarator(placeholder, allow_abstract);
            accept_punct(")");
            name = d.name;
            Type* suffixed = apply_suffixes(base);
            if (d.type == placeholder) return suffixed;   // group carried no operators of its own
            Type* n = d.type;                             // walk to the innermost leaf and rebind it
            while (n->inner && n->inner != placeholder) n = n->inner;
            n->inner = suffixed;
            return d.type;
        }
    }

    // Name (unless abstract).
    if (name.empty() && is_ident()) { name = tok().text; advance(); }

    return apply_suffixes(base);
}

// (declared but replaced by inline logic above; kept for header compatibility)
std::span<Decl*> Parser::parameter_list(bool& variadic) {
    variadic = false;
    std::vector<Decl*> params;
    if (is_punct(")")) return {};
    // `(void)` -> no parameters.
    if (is_kw("void") && peek(1).is_punct(")")) { advance(); return {}; }
    for (;;) {
        if (is_punct("...")) { advance(); variadic = true; break; }
        std::size_t before = pos_;
        DeclSpec spec;
        if (!declaration_specifiers(spec, /*decl_context=*/true)) {
            // Bare K&R identifier list (a parameter name with no type).
            if (is_ident()) { Decl* p = new_decl(DeclKind::Param); p->name = tok().text; advance(); params.push_back(p); }
            else break;
        } else {
            Type* base = type_from_spec(spec);
            Declarator d = declarator(base, true);
            Decl* p = new_decl(DeclKind::Param);
            p->name = d.name; p->type = d.type;
            params.push_back(p);
        }
        if (panic_) { panic_ = false; break; }
        if (!accept_punct(",")) break;
        if (pos_ == before) { advance(); break; }
    }
    return commit(params);
}

Type* Parser::type_name() {
    DeclSpec spec;
    declaration_specifiers(spec);
    Type* base = type_from_spec(spec);
    if (is_punct("*") || is_punct("(") || is_punct("[")) {
        Declarator d = declarator(base, true);
        return d.type;
    }
    return base;
}

//------------------------------------------------------------------------------
Decl* Parser::external_declaration() {
    // The declaration's FIRST token, captured before anything is consumed. Decl nodes are created
    // part-way through parsing, so this is the only point at which the start is still known.
    const std::size_t decl_start_tok = pos_;

    // Stray semicolon.
    if (accept_punct(";")) return nullptr;

    // _Static_assert declaration.
    if (is_kw("_Static_assert")) {
        Decl* d = new_decl(DeclKind::StaticAssert);
        advance();
        if (is_punct("(")) skip_balanced_parens();
        accept_punct(";");
        return d;
    }
    // A GNU top-level `__asm(...)`.
    if (tok().kind == TokenKind::Identifier && (tok().text == "__asm" || tok().text == "asm")) {
        skip_asm(); accept_punct(";"); return nullptr;
    }

    DeclSpec spec;
    if (!declaration_specifiers(spec, /*decl_context=*/true)) {
        fail(FailKind::UnsupportedGrammar, "expected a declaration");
        return nullptr;
    }
    if (panic_) return nullptr;

    Type* base = type_from_spec(spec);
    const bool is_typedef = (spec.storage & SC_typedef) != 0;

    // `struct Foo;` / `enum E {..};` with no declarator.
    if (accept_punct(";")) {
        Decl* d = new_decl(DeclKind::Tag);
        d->type = base;
        if (base && base->tag_def) d->name = base->name;
        finish_decl_span(d, decl_start_tok);
        return d;
    }

    Decl* first = nullptr;
    std::vector<Decl*> more;
    for (;;) {
        Declarator d = declarator(base, false);
        if (panic_) return first;

        std::vector<Attr*> da; parse_attribute_specifiers(da);

        // Function definition: a function declarator followed by '{' (or K&R decls then '{').
        if (d.type && d.type->kind == TypeKind::Function && (is_punct("{") ||
            (starts_declaration() /* K&R param decls */))) {
            // Skip any K&R parameter declarations before the body.
            while (!at_end() && !is_punct("{") && !is_punct(";")) {
                std::size_t b = pos_;
                std::vector<Decl*> kr; DeclSpec ks;
                if (declaration_specifiers(ks)) { Type* kb = type_from_spec(ks);
                    for (;;) { Declarator kd = declarator(kb, false); (void)kd; if (!accept_punct(",")) break; }
                }
                accept_punct(";");
                if (pos_ == b) break;
            }
            if (is_punct("{")) {
                Decl* fn = new_decl(DeclKind::Function);
                fn->name = d.name; fn->type = d.type; fn->storage = spec.storage;
                if (!da.empty()) fn->attrs = commit(da);
                fn->children = d.type->params;
                push_scope();
                fn->body = compound_statement();
                pop_scope();
                finish_decl_span(fn, decl_start_tok);   // signature through closing brace
                if (panic_) return fn;
                return fn;
            }
        }

        Decl* decl = new_decl(is_typedef ? DeclKind::Typedef : DeclKind::Var);
        decl->name = d.name; decl->type = d.type; decl->storage = spec.storage;
        if (!da.empty()) decl->attrs = commit(da);
        if (is_typedef) register_typedef(d.name);
        if (accept_punct("=")) decl->init = initializer();

        if (!first) first = decl; else more.push_back(decl);
        if (accept_punct(",")) { if (panic_) break; continue; }
        break;
    }
    accept_punct(";");

    // Prototypes, typedefs and variable declarations all end here. Each declarator gets the WHOLE
    // declaration's range: `int a = 1, b = 2;` gives both `a` and `b` the full statement, because
    // the shared specifiers are part of each one's meaning and cannot be split between them.
    finish_decl_span(first, decl_start_tok);
    for (Decl* d : more) finish_decl_span(d, decl_start_tok);

    if (!more.empty() && first) {
        // Attach siblings so a multi-declarator line is not lost (they become children).
        more.insert(more.begin(), first);
        Decl* group = new_decl(DeclKind::Empty);
        group->children = commit(more);
        finish_decl_span(group, decl_start_tok);
        return group;
    }
    return first;
}

//------------------------------------------------------------------------------
// Statements.
//------------------------------------------------------------------------------
Stmt* Parser::compound_statement() {
    Stmt* s = new_stmt(StmtKind::Compound);
    if (!accept_punct("{")) { fail(FailKind::ParserBug, "expected '{'"); return s; }
    push_scope();
    std::vector<Stmt*> items;
    while (!at_end() && !is_punct("}")) {
        std::size_t before = pos_;
        Stmt* item = declaration_or_statement();
        if (panic_) {
            // Recover inside a block: skip to next ';' or '}' at this depth.
            int depth = 0;
            while (!at_end()) {
                if (is_punct("{")) { ++depth; advance(); continue; }
                if (is_punct("}")) { if (depth == 0) break; --depth; advance(); continue; }
                if (is_punct(";") && depth == 0) { advance(); break; }
                advance();
            }
            panic_ = false;
            ++stats_.recoveries;
        } else if (item) {
            items.push_back(item);
        }
        if (pos_ == before) advance();
    }
    pop_scope();
    accept_punct("}");
    s->body = commit(items);
    return s;
}

Stmt* Parser::declaration_or_statement() {
    if (starts_declaration()) {
        // Capture the declaration's OWN start before consuming it. new_stmt() below stamps the span
        // of whatever token is current when it runs, and by then the declaration and its trailing
        // ';' are already consumed - so the Decl statement would otherwise take the NEXT statement's
        // line. That mis-attribution made a declaration-with-initializer (`int64_t r = a + b;`) carry
        // no coverage probe on its own line: the probe landed on the following line, which then held
        // two, and the declaration's line showed permanently unpainted despite always executing.
        const auto decl_start_span = tok().span;
        std::vector<Decl*> decls;
        DeclSpec spec;
        if (!declaration_specifiers(spec)) { advance(); return nullptr; }
        Type* base = type_from_spec(spec);
        const bool is_typedef = (spec.storage & SC_typedef) != 0;
        if (!accept_punct(";")) {
            for (;;) {
                Declarator d = declarator(base, false);
                std::vector<Attr*> da; parse_attribute_specifiers(da);
                Decl* decl = new_decl(is_typedef ? DeclKind::Typedef : DeclKind::Var);
                decl->name = d.name; decl->type = d.type; decl->storage = spec.storage;
                if (!da.empty()) decl->attrs = commit(da);
                if (is_typedef) register_typedef(d.name);
                if (accept_punct("=")) decl->init = initializer();
                decls.push_back(decl);
                if (panic_) break;
                if (accept_punct(",")) continue;
                break;
            }
            accept_punct(";");
        }
        Stmt* st = new_stmt(StmtKind::Decl);
        st->span = decl_start_span;   // the declaration's start, not the next token new_stmt() saw
        Decl* container = new_decl(DeclKind::Empty);
        container->children = commit(decls);
        st->decl = container;
        return st;
    }
    return statement();
}

Stmt* Parser::statement() {
    // Labels: identifier ':'   (not '::', not ternary).
    if (is_ident() && peek(1).is_punct(":")) {
        Stmt* s = new_stmt(StmtKind::Label); s->name = tok().text; advance(); advance();
        s->then_s = statement();
        return s;
    }
    if (is_punct("{")) return compound_statement();
    if (accept_punct(";")) return new_stmt(StmtKind::Empty);

    if (is_kw("if")) {
        Stmt* s = new_stmt(StmtKind::If); advance(); accept_punct("(");
        s->expr = expression(); accept_punct(")");
        s->then_s = statement();
        if (accept_kw("else")) s->else_s = statement();
        return s;
    }
    if (is_kw("while")) {
        Stmt* s = new_stmt(StmtKind::While); advance(); accept_punct("(");
        s->expr = expression(); accept_punct(")"); s->then_s = statement(); return s;
    }
    if (is_kw("do")) {
        Stmt* s = new_stmt(StmtKind::DoWhile); advance();
        s->then_s = statement();
        accept_kw("while"); accept_punct("("); s->expr = expression(); accept_punct(")"); accept_punct(";");
        return s;
    }
    if (is_kw("for")) {
        Stmt* s = new_stmt(StmtKind::For); advance(); accept_punct("(");
        if (starts_declaration()) s->init = declaration_or_statement();
        else { if (!is_punct(";")) { Stmt* es = new_stmt(StmtKind::Expr); es->expr = expression(); s->init = es; } accept_punct(";"); }
        if (!is_punct(";")) s->e2 = expression(); accept_punct(";");
        if (!is_punct(")")) s->e3 = expression(); accept_punct(")");
        s->then_s = statement();
        return s;
    }
    if (is_kw("switch")) {
        Stmt* s = new_stmt(StmtKind::Switch); advance(); accept_punct("(");
        s->expr = expression(); accept_punct(")"); s->then_s = statement(); return s;
    }
    if (is_kw("case")) {
        Stmt* s = new_stmt(StmtKind::Case); advance(); s->expr = conditional_expr(); accept_punct(":");
        s->then_s = statement(); return s;
    }
    if (is_kw("default")) {
        Stmt* s = new_stmt(StmtKind::Default); advance(); accept_punct(":"); s->then_s = statement(); return s;
    }
    if (is_kw("return")) {
        Stmt* s = new_stmt(StmtKind::Return); advance();
        if (!is_punct(";")) s->expr = expression(); accept_punct(";"); return s;
    }
    if (is_kw("break"))    { Stmt* s = new_stmt(StmtKind::Break); advance(); accept_punct(";"); return s; }
    if (is_kw("continue")) { Stmt* s = new_stmt(StmtKind::Continue); advance(); accept_punct(";"); return s; }
    if (is_kw("goto"))     { Stmt* s = new_stmt(StmtKind::Goto); advance(); if (is_ident()) { s->name = tok().text; advance(); } accept_punct(";"); return s; }

    // Inline asm statement.
    if (tok().kind == TokenKind::Identifier && (tok().text == "__asm" || tok().text == "asm" || tok().text == "__asm__")) {
        Stmt* s = new_stmt(StmtKind::Asm); skip_asm(); accept_punct(";"); return s;
    }

    // Expression statement.
    Stmt* s = new_stmt(StmtKind::Expr);
    s->expr = expression();
    accept_punct(";");
    return s;
}

//------------------------------------------------------------------------------
// Expressions.
//------------------------------------------------------------------------------
Expr* Parser::expression() {
    Expr* e = assignment_expr();
    while (is_punct(",")) {
        Expr* c = new_expr(ExprKind::Comma); c->text = ","; advance();
        c->a = e; c->b = assignment_expr(); e = c;
        if (panic_) break;
    }
    return e;
}

Expr* Parser::assignment_expr() {
    Expr* lhs = conditional_expr();
    static const std::array<std::string_view, 11> ops = {
        "=","+=","-=","*=","/=","%=","<<=",">>=","&=","^=","|="};
    for (std::string_view op : ops) {
        if (is_punct(op)) {
            Expr* e = new_expr(ExprKind::Assign); e->text = op; advance();
            e->a = lhs; e->b = assignment_expr(); return e;
        }
    }
    return lhs;
}

Expr* Parser::conditional_expr() {
    Expr* c = binary_expr(1);
    if (is_punct("?")) {
        Expr* e = new_expr(ExprKind::Conditional); advance();
        e->a = c; e->b = expression(); accept_punct(":"); e->c = conditional_expr();
        return e;
    }
    return c;
}

Expr* Parser::binary_expr(int min_prec) {
    Expr* lhs = cast_expr();
    for (;;) {
        if (panic_) break;
        std::string_view op = tok().is(TokenKind::Punctuator) ? tok().text : std::string_view{};
        int prec = 0;
        if      (op == "*" || op == "/" || op == "%") prec = 10;
        else if (op == "+" || op == "-") prec = 9;
        else if (op == "<<" || op == ">>") prec = 8;
        else if (op == "<" || op == "<=" || op == ">" || op == ">=") prec = 7;
        else if (op == "==" || op == "!=") prec = 6;
        else if (op == "&") prec = 5;
        else if (op == "^") prec = 4;
        else if (op == "|") prec = 3;
        else if (op == "&&") prec = 2;
        else if (op == "||") prec = 1;
        if (prec == 0 || prec < min_prec) break;
        advance();
        Expr* rhs = binary_expr(prec + 1);
        Expr* e = new_expr(ExprKind::Binary); e->text = op; e->a = lhs; e->b = rhs;
        lhs = e;
    }
    return lhs;
}

Expr* Parser::cast_expr() {
    if (is_punct("(") && (peek(1).kind == TokenKind::Identifier) ) {
        // Might be a cast or compound literal: '(' type-name ')' ...
        const Token& p1 = peek(1);
        bool looks_type = is_c_keyword(p1.text)
            ? (p1.text=="void"||p1.text=="char"||p1.text=="short"||p1.text=="int"||p1.text=="long"||
               p1.text=="float"||p1.text=="double"||p1.text=="signed"||p1.text=="unsigned"||
               p1.text=="_Bool"||p1.text=="struct"||p1.text=="union"||p1.text=="enum"||
               p1.text=="const"||p1.text=="volatile"||p1.text=="_Atomic"||p1.text=="_Complex")
            : (is_typedef_name(p1.text) ||
               (profile_ && profile_->find_keyword(p1.text) &&
                (profile_->find_keyword(p1.text)->kind == profile::KeywordKind::TypeKeyword ||
                 profile_->find_keyword(p1.text)->kind == profile::KeywordKind::TypeQualifier)));
        if (looks_type) {
            std::size_t save = pos_;
            advance();                          // (
            Type* t = type_name();
            if (accept_punct(")")) {
                if (is_punct("{")) {            // compound literal
                    Expr* e = new_expr(ExprKind::CompoundLiteral); e->type = t; e->a = initializer(); return postfix_tail(e);
                }
                Expr* e = new_expr(ExprKind::Cast); e->type = t; e->a = cast_expr(); return e;
            }
            pos_ = save;                        // not a cast after all
        }
    }
    return unary_expr();
}

Expr* Parser::unary_expr() {
    std::string_view op = tok().is(TokenKind::Punctuator) ? tok().text : std::string_view{};
    if (op == "++" || op == "--") {
        Expr* e = new_expr(ExprKind::Unary); e->text = op; advance(); e->a = unary_expr(); return e;
    }
    if (op == "&" || op == "*" || op == "+" || op == "-" || op == "~" || op == "!") {
        Expr* e = new_expr(ExprKind::Unary); e->text = op; advance(); e->a = cast_expr(); return e;
    }
    if (is_kw("sizeof")) {
        advance();
        if (is_punct("(") && is_type_start_at(peek(1))) {
            std::size_t save = pos_; advance(); Type* t = type_name();
            if (accept_punct(")")) { Expr* e = new_expr(ExprKind::SizeofType); e->type = t; return e; }
            pos_ = save;
        }
        Expr* e = new_expr(ExprKind::SizeofExpr); e->a = unary_expr(); return e;
    }
    if (is_kw("_Alignof")) {
        advance(); Expr* e = new_expr(ExprKind::AlignofType);
        if (is_punct("(")) { advance(); e->type = type_name(); accept_punct(")"); }
        return e;
    }
    return postfix_expr();
}

// Shared postfix continuation (also used after a compound literal).
Expr* Parser::postfix_tail(Expr* e) {
    for (;;) {
        if (is_punct("[")) { advance(); Expr* s = new_expr(ExprKind::Subscript); s->a = e; s->b = expression(); accept_punct("]"); e = s; continue; }
        if (is_punct("(")) { Expr* c = new_expr(ExprKind::Call); c->a = e; c->list = argument_list(); e = c; continue; }
        if (is_punct(".")) { advance(); Expr* m = new_expr(ExprKind::Member); m->a = e; if (tok().kind==TokenKind::Identifier){m->text=tok().text; advance();} e = m; continue; }
        if (is_punct("->")){ advance(); Expr* m = new_expr(ExprKind::Member); m->arrow=true; m->a = e; if (tok().kind==TokenKind::Identifier){m->text=tok().text; advance();} e = m; continue; }
        if (is_punct("++") || is_punct("--")) { Expr* u = new_expr(ExprKind::Unary); u->postfix=true; u->text=tok().text; u->a=e; advance(); e=u; continue; }
        break;
    }
    return e;
}

Expr* Parser::postfix_expr() { return postfix_tail(primary_expr()); }

Expr* Parser::primary_expr() {
    const Token& t = tok();
    if (t.kind == TokenKind::PpNumber) {
        Expr* e = new_expr(number_is_float(t.text) ? ExprKind::FloatLit : ExprKind::IntLit);
        e->text = t.text; advance(); return e;
    }
    if (t.kind == TokenKind::CharConstant) { Expr* e = new_expr(ExprKind::CharLit); e->text = t.text; advance(); return e; }
    if (t.kind == TokenKind::StringLiteral) {
        Expr* e = new_expr(ExprKind::StringLit); e->text = t.text; advance();
        while (tok().kind == TokenKind::StringLiteral) advance();   // adjacent concatenation
        return e;
    }
    if (is_kw("_Generic")) {                    // consume a generic selection
        advance(); if (is_punct("(")) skip_balanced_parens();
        return new_expr(ExprKind::GenericSelection);
    }
    if (is_ident()) { Expr* e = new_expr(ExprKind::Ident); e->text = t.text; advance(); return e; }
    if (is_punct("(")) {
        advance();
        if (is_punct("{")) {                    // GNU statement expression ({ ... })
            Expr* e = new_expr(ExprKind::Paren); (void)compound_statement(); accept_punct(")"); return e;
        }
        Expr* inner = expression(); accept_punct(")");
        Expr* e = new_expr(ExprKind::Paren); e->a = inner; return e;
    }
    // Unknown primary: emit an Error node and let recovery handle it.
    fail(FailKind::UnsupportedGrammar, "expected an expression");
    return new_expr(ExprKind::Error);
}

std::span<Expr*> Parser::argument_list() {
    advance();                                  // (
    std::vector<Expr*> args;
    if (!is_punct(")")) {
        for (;;) {
            args.push_back(assignment_expr());
            if (panic_) break;
            if (!accept_punct(",")) break;
        }
    }
    accept_punct(")");
    return commit(args);
}

Expr* Parser::initializer() {
    if (is_punct("{")) {
        Expr* e = new_expr(ExprKind::InitList); advance();
        std::vector<Expr*> elems;
        while (!at_end() && !is_punct("}")) {
            // Designators: .field / [const-expr]  (possibly chained) then '='.
            if (is_punct(".") || is_punct("[")) {
                while (is_punct(".") || is_punct("[")) {
                    if (accept_punct(".")) { if (tok().kind==TokenKind::Identifier) advance(); }
                    else { advance(); (void)conditional_expr(); accept_punct("]"); }
                }
                accept_punct("=");
            }
            elems.push_back(initializer());
            if (panic_) break;
            if (!accept_punct(",")) break;
        }
        accept_punct("}");
        e->list = commit(elems);
        return e;
    }
    return assignment_expr();
}

}  // namespace cdi::frontend
