// semantic/semantic_model.h - the resolved semantic model of one translation unit (M5).
//
// PURPOSE
//   Where the AST's *names* become *bindings*. The parser produced a compiler-independent
//   syntax tree; semantic analysis attaches meaning: every typedef/tag reference bound to its
//   definition, every identifier reference bound to a symbol, enum constants evaluated,
//   struct members resolvable. It answers "what does this program mean?".
//
// WHAT LIVES HERE
//   - Symbol      : a named entity (variable, function, typedef, tag, enum constant, ...).
//   - Scope       : one lexical scope, with C's TWO namespaces (ordinary + tags).
//   - SemanticModel: the per-TU result - the file scope, the stats, and the diagnostics.
//
// DEPENDENCIES  Core (Arena, SourceSpan, DiagnosticSink), Frontend (AST). It does not re-parse
//   or re-lex; it consumes the AST the parser already built.
//
// THREAD SAFETY  One SemanticModel per TU, built single-threaded, then read-only.

#pragma once

#include "core/arena.h"
#include "frontend/ast.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace cdi::semantic {

using cdi::frontend::Decl;
using cdi::frontend::Type;
using cdi::frontend::Expr;

enum class SymbolKind : std::uint8_t {
    Variable, Function, Typedef, Struct, Union, Enum, EnumConstant, Parameter, Field, Label,
};

[[nodiscard]] const char* to_string(SymbolKind k) noexcept;

struct Scope;

struct Symbol {
    SymbolKind        kind = SymbolKind::Variable;
    std::string_view  name;
    Decl*             decl = nullptr;   // the declaration that introduced it (null: builtin)
    Type*             type = nullptr;   // resolved type (var/func/typedef/field/param/enum)
    Scope*            owner = nullptr;

    // Tags (struct/union/enum): the scope holding the member/enumerator symbols, once defined.
    Scope*            members = nullptr;
    bool              defined = false;  // tag has a body / function has a definition

    // Enum constants: the evaluated integer value.
    long long         const_value = 0;
    bool              has_const_value = false;
};

// One lexical scope. C keeps TWO independent namespaces at each scope: ordinary identifiers
// (objects, functions, typedefs, enum constants) and tags (struct/union/enum). Labels are
// function-scoped and struct members are per-tag; those are handled by dedicated scopes.
struct Scope {
    enum class Kind : std::uint8_t { File, Function, Block, Prototype, StructBody };
    Kind    kind = Kind::Block;
    Scope*  parent = nullptr;

    std::unordered_map<std::string, Symbol*> ordinary;
    std::unordered_map<std::string, Symbol*> tags;
    std::vector<Symbol*> members_in_order;   // StructBody: fields in declaration order

    [[nodiscard]] Symbol* find_ordinary_local(std::string_view n) const {
        auto it = ordinary.find(std::string(n));
        return it == ordinary.end() ? nullptr : it->second;
    }
    [[nodiscard]] Symbol* find_tag_local(std::string_view n) const {
        auto it = tags.find(std::string(n));
        return it == tags.end() ? nullptr : it->second;
    }
    // Lookups that walk outward to enclosing scopes.
    [[nodiscard]] Symbol* lookup_ordinary(std::string_view n) const {
        for (const Scope* s = this; s; s = s->parent)
            if (Symbol* r = s->find_ordinary_local(n)) return r;
        return nullptr;
    }
    [[nodiscard]] Symbol* lookup_tag(std::string_view n) const {
        for (const Scope* s = this; s; s = s->parent)
            if (Symbol* r = s->find_tag_local(n)) return r;
        return nullptr;
    }
};

// The resolution scorecard - the M5 primary metric and its breakdown.
struct SemanticStats {
    std::size_t type_refs = 0,      type_refs_resolved = 0;      // typedef/tag name references
    std::size_t idents = 0,         idents_resolved = 0;          // identifier expressions
    std::size_t members = 0,        members_resolved = 0;         // a.b / a->b field accesses
    std::size_t functions = 0;                                    // functions declared
    std::size_t calls = 0,          calls_resolved = 0;           // calls bound to a function
    std::size_t typedefs = 0;                                     // typedefs declared
    std::size_t tags = 0;                                         // struct/union/enum defined
    std::size_t symbols = 0;                                      // total symbols bound
    std::size_t diagnostics = 0;
    std::vector<std::string> unresolved;                          // sample of unresolved names
};

class SemanticModel {
public:
    SemanticModel() { file_scope_ = new_scope(Scope::Kind::File, nullptr); }

    [[nodiscard]] Scope* file_scope() const noexcept { return file_scope_; }
    [[nodiscard]] SemanticStats& stats() noexcept { return stats_; }
    [[nodiscard]] const SemanticStats& stats() const noexcept { return stats_; }
    [[nodiscard]] core::Arena& arena() noexcept { return arena_; }

    // Scopes hold std::unordered_map/vector, so they are heap-owned (the Arena runs no
    // destructors). Symbols are trivially-destructible PODs and live in the Arena.
    Scope*  new_scope(Scope::Kind k, Scope* parent) {
        scopes_.push_back(std::make_unique<Scope>());
        Scope* s = scopes_.back().get();
        s->kind = k; s->parent = parent;
        return s;
    }
    Symbol* new_symbol(SymbolKind k, std::string_view name) {
        Symbol* s = arena_.create<Symbol>();
        s->kind = k; s->name = name;
        ++stats_.symbols;
        return s;
    }

    // Reference bindings live in side tables so the (frozen) AST needs no new fields.
    void bind_ref(const Expr* e, Symbol* s) { ref_bindings_[e] = s; }
    [[nodiscard]] Symbol* ref_of(const Expr* e) const {
        auto it = ref_bindings_.find(e); return it == ref_bindings_.end() ? nullptr : it->second;
    }

    // Tag symbols keyed by their defining Decl, so a resolved Tag type (which stores the Decl,
    // not the Symbol - the AST is frozen) can recover its member scope.
    void register_tag(const Decl* def, Symbol* s) { if (def) tag_by_decl_[def] = s; }
    [[nodiscard]] Symbol* tag_of_decl(const Decl* def) const {
        auto it = tag_by_decl_.find(def); return it == tag_by_decl_.end() ? nullptr : it->second;
    }

private:
    core::Arena   arena_;
    std::vector<std::unique_ptr<Scope>> scopes_;
    Scope*        file_scope_ = nullptr;
    SemanticStats stats_;
    std::unordered_map<const Expr*, Symbol*> ref_bindings_;
    std::unordered_map<const Decl*, Symbol*> tag_by_decl_;
};

}  // namespace cdi::semantic
