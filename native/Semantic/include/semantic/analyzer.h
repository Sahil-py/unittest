// semantic/analyzer.h - builds a SemanticModel from a parsed translation unit (M5).
//
// PURPOSE
//   Run the resolution passes over the AST: declaration binding, scope construction, typedef
//   / tag / enum resolution, struct-member resolution, reference binding, and constant
//   evaluation where the grammar requires it (enum values, array sizes, bit-field widths).
//
// COMPILER-INDEPENDENCE
//   Extensions reach semantics only as generic Attr/Type data the parser already attached;
//   the analyzer consults the CompilerProfile only to recognise extension base types and
//   attribute meaning. It never hard-codes a TASKING spelling.
//
// PARSER RECOVERY BECOMES SEMANTIC INPUT
//   A Type the parser guessed (`Type::implicit`) is NOT assumed resolved. The analyzer looks
//   its name up like any other; if it binds, good; if not, it is reported as an unresolved
//   type reference - preserving parser robustness without faking semantic correctness.
//
// DEPENDENCIES  Core, Frontend (AST), Profile, semantic/semantic_model.

#pragma once

#include "core/diagnostic.h"
#include "frontend/ast.h"
#include "profile/compiler_profile.h"
#include "semantic/semantic_model.h"

namespace cdi::semantic {

using cdi::frontend::Stmt;

class Analyzer {
public:
    Analyzer(const profile::CompilerProfile* profile, core::DiagnosticSink& diags)
        : profile_(profile), diags_(diags) {}

    // Analyze one translation unit into `model`. Idempotent per model.
    void analyze(Decl* translation_unit, SemanticModel& model);

private:
    // declaration binding
    void bind_decl(Decl* d, Scope* scope);
    Symbol* declare(SymbolKind kind, std::string_view name, Type* type, Decl* decl, Scope* scope);
    Symbol* bind_tag(Type* tag_type, Scope* scope);

    // type resolution
    void resolve_type(Type* t, Scope* scope);
    Symbol* resolve_tag_reference(Type* t, Scope* scope);

    // statements / expressions
    void walk_stmt(Stmt* s, Scope* scope);
    void walk_block(Stmt* compound, Scope* fn_scope);
    void walk_expr(Expr* e, Scope* scope);

    // helpers
    Type*   type_of(Expr* e, Scope* scope);
    Symbol* struct_symbol_of(Type* t);      // strip typedef/qual/pointer -> a defined tag
    Type*   strip_to_named(Type* t);        // resolve typedef chain to underlying
    long long eval_const(Expr* e, Scope* scope, bool& ok);
    void    note_unresolved(std::string_view name);

    const profile::CompilerProfile* profile_;
    core::DiagnosticSink&           diags_;
    SemanticModel*                  model_ = nullptr;
    int                             enum_counter_ = 0;
};

}  // namespace cdi::semantic
