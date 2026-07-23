// frontend/parser.h - a recursive-descent ISO C parser over a preprocessed token stream.
//
// PURPOSE
//   Consume the tokens the preprocessor already produced and build a compiler-independent
//   AST (frontend/ast.h). It does NOT reopen files or expand macros - preprocessing is done.
//
// COMPILER-INDEPENDENCE (enforced, not aspirational)
//   The parser hard-codes ISO C only. Every TASKING spelling (`__near`, `__packed__`,
//   `__interrupt(3)`, extension types, `__attribute__`) is recognised by ASKING THE PROFILE
//   and folded into generic Attr/Type nodes. Remove the profile and the parser still parses
//   ISO C; swap the profile and a different compiler's extensions are understood - with no
//   change here. That is ADR-002.
//
// ERROR RECOVERY
//   A syntax error does not abort the translation unit. The parser records a classified
//   ParseFailure and resynchronises at the next declaration boundary, so one unsupported
//   construct costs one declaration, not the whole file. This is what makes "parser coverage
//   of the corpus" a meaningful, monotonically-improvable metric.
//
// DEPENDENCIES  Core (Arena, DiagnosticSink), Profile (CompilerProfile), frontend/{token,ast}.

#pragma once

#include "core/arena.h"
#include "core/diagnostic.h"
#include "frontend/ast.h"
#include "frontend/token.h"
#include "profile/compiler_profile.h"

#include <span>
#include <string>
#include <unordered_set>
#include <vector>

namespace cdi::frontend {

// Where a parse failure's root cause lives (the user's classification taxonomy).
enum class FailKind : std::uint8_t {
    UnsupportedGrammar,     // valid C we do not parse yet
    UnsupportedExtension,   // a TASKING extension the parser mishandled
    UnsupportedAttribute,   // an attribute form we did not consume
    ParserBug,              // an internal invariant broke
    PreprocessorIssue,      // token stream is wrong because preprocessing was (e.g. a
                            // missing header left an undefined type)
};

[[nodiscard]] const char* to_string(FailKind k) noexcept;

struct ParseFailure {
    FailKind         kind = FailKind::UnsupportedGrammar;
    std::string      message;      // e.g. "expected ';', got 'foo'"
    std::string_view near_text;    // the offending token spelling
    core::SourceSpan span;
};

struct ParseStats {
    std::size_t external_decls = 0;   // top-level declarations successfully produced
    std::size_t recoveries     = 0;   // resync points hit
};

class Parser {
public:
    // `tokens` is the preprocessed stream (Comments/NewLines are filtered internally). It must
    // outlive the parser and the AST (token text views back it).
    Parser(std::span<const Token> tokens, const profile::CompilerProfile* profile,
           core::Arena& arena, core::DiagnosticSink& diags);

    // Parse a whole translation unit. Never returns null; on total failure the unit has an
    // Error child. Individual bad declarations become recorded failures, not a null result.
    [[nodiscard]] Decl* parse_translation_unit();

    [[nodiscard]] const std::vector<ParseFailure>& failures() const noexcept { return failures_; }
    [[nodiscard]] const ParseStats& stats() const noexcept { return stats_; }

private:
    // --- token cursor ---
    // Extend `d`'s span to cover the whole declaration: from the first token of the
    // declaration-specifiers through the last token consumed (the closing `}` of a function body,
    // or the `;` of a declaration).
    //
    // Decl nodes are created part-way through parsing, so `new_decl` can only capture the token
    // that happens to be current - for a function definition that is the opening brace. Every
    // consumer that wanted the declaration's text therefore got ONE TOKEN: the test-plan source
    // slice was 1 byte for every function in every file, and reported locations pointed at the
    // brace rather than the signature.
    //
    // Byte offsets only. Line numbers stay 0 here by design and are derived on demand by
    // SourceManager::resolve_lines - the same contract every other span follows.
    void finish_decl_span(Decl* d, std::size_t first_tok) const noexcept;

    const Token& tok() const noexcept { return toks_[pos_]; }
    const Token& peek(std::size_t n = 1) const noexcept;
    bool  at_end() const noexcept { return toks_[pos_].is_eof(); }
    void  advance() noexcept { if (!at_end()) ++pos_; }
    bool  is_punct(std::string_view p) const noexcept { return tok().is_punct(p); }
    bool  accept_punct(std::string_view p) noexcept;
    bool  is_kw(std::string_view k) const noexcept;     // ISO C keyword match
    bool  accept_kw(std::string_view k) noexcept;
    bool  is_ident() const noexcept;

    // --- errors / recovery ---
    void  fail(FailKind kind, std::string msg);
    void  sync_to_declaration();       // skip to the next ';' or top-level '}' after an error
    [[nodiscard]] bool panic() const noexcept { return panic_; }

    // --- typedef / tag scope (the classic identifier-vs-typedef-name disambiguation) ---
    void  push_scope();
    void  pop_scope();
    void  register_typedef(std::string_view name);
    [[nodiscard]] bool is_typedef_name(std::string_view name) const;

    // --- profile-driven extension recognition ---
    [[nodiscard]] const profile::KeywordInfo* ext_keyword() const;   // classify tok() via profile
    bool  parse_attribute_specifiers(std::vector<Attr*>& out);       // __attribute__/__ quals
    bool  parse_gnu_attribute(std::vector<Attr*>& out);              // __attribute__((...))
    void  skip_balanced_parens();
    void  skip_asm();

    // --- declarations ---
    struct DeclSpec {
        std::uint32_t     storage = 0;
        std::uint32_t     builtin = 0;
        std::uint32_t     quals   = 0;
        Type*             base    = nullptr;   // typedef/tag/extension base type (if any)
        std::vector<Attr*> attrs;
        bool              has_type_specifier = false;
    };
    Decl* external_declaration();
    // `decl_context` = we are somewhere only a declaration is legal (file scope, parameter,
    // struct field). There, an unknown identifier that is followed by a declarator is taken
    // as an implicit (unknown-header) type. Off at block scope, where `a * b;` is ambiguous.
    bool  declaration_specifiers(DeclSpec& spec, bool decl_context = false);
    Type* type_from_spec(const DeclSpec& spec);
    Type* parse_struct_or_union(TagKind kind);
    Type* parse_enum();

    struct Declarator { std::string_view name; Type* type = nullptr; core::SourceSpan span; };
    Declarator declarator(Type* base, bool allow_abstract);
    Type*      direct_declarator_suffix(Type* base, std::string_view& name, bool allow_abstract);
    Type*      type_name();                          // for casts / sizeof(type)
    std::span<Decl*> parameter_list(bool& variadic);

    // --- statements ---
    Stmt* statement();
    Stmt* compound_statement();
    Stmt* declaration_or_statement();

    // --- expressions ---
    Expr* expression();
    Expr* assignment_expr();
    Expr* conditional_expr();
    Expr* binary_expr(int min_prec);
    Expr* cast_expr();
    Expr* unary_expr();
    Expr* postfix_expr();
    Expr* postfix_tail(Expr* base);
    Expr* primary_expr();
    Expr* initializer();
    std::span<Expr*> argument_list();

    // --- helpers ---
    Expr* new_expr(ExprKind k);
    Stmt* new_stmt(StmtKind k);
    Decl* new_decl(DeclKind k);
    Type* new_type(TypeKind k);
    Attr* new_attr(std::string_view name);
    template <typename T> std::span<T*> commit(std::vector<T*>& v);
    [[nodiscard]] bool starts_declaration() const;
    [[nodiscard]] bool is_type_start_at(const Token& t) const;

    std::span<const Token>            toks_;
    const profile::CompilerProfile*   profile_;
    core::Arena&                      arena_;
    core::DiagnosticSink&             diags_;
    std::size_t                       pos_ = 0;
    bool                              panic_ = false;
    std::vector<ParseFailure>         failures_;
    ParseStats                        stats_;
    std::vector<std::unordered_set<std::string>> typedef_scopes_;
    int                               guard_ = 0;   // no-progress safety net
};

}  // namespace cdi::frontend
