// analysis/program_analyzer.h - builds a ProgramModel from a TU + its SemanticModel (M6).
//
// Consumes the resolved semantic model (symbol bindings) and the AST, and produces the
// program-analysis graphs: call graph, per-function CFGs, global read/write sets, indirect
// call candidates, reachability, and external-dependency classification.
//
// DEPENDENCIES  Core, Frontend (AST), Semantic, analysis/program_model.

#pragma once

#include "analysis/program_model.h"
#include "frontend/ast.h"
#include "semantic/semantic_model.h"

#include <unordered_map>
#include <vector>

namespace cdi::analysis {

using cdi::semantic::SemanticModel;

class ProgramAnalyzer {
public:
    explicit ProgramAnalyzer(SemanticModel& sema) : sema_(sema) {}

    // `attr` (optional) attributes each declaration to its origin (M6.5). When present, Analysis
    // computes the origin ONCE and drops Toolchain (compiler/system-header) declarations so the
    // program model represents only the user's program. When null (or when it reports Unknown, as
    // on the rendered path with no linemarkers), nothing is filtered - behaviour is unchanged.
    void analyze(Decl* translation_unit, ProgramModel& model,
                 const IOriginAttributor* attr = nullptr);

private:
    // pass 1: index functions and globals from the file scope.
    void index_symbols(ProgramModel& model);
    // pass 2: walk bodies + global initialisers for calls, reads/writes, address-taken.
    void walk_function(FunctionInfo& fi);
    void walk_expr(const Expr* e, FunctionInfo* fi, bool write_ctx);
    void walk_stmt(const Stmt* s, FunctionInfo* fi);
    void record_ref(Symbol* s, FunctionInfo* fi, bool write_ctx, const Expr* at);

    // pass 3/4.
    void resolve_indirect_candidates(ProgramModel& model);
    void compute_reachability(ProgramModel& model);
    void classify_externals(ProgramModel& model);
    void build_cfg(const Stmt* body, Cfg& cfg);

    // helpers
    FunctionInfo* fn_of(const Symbol* s);
    GlobalInfo*   global_of(const Symbol* s);
    static bool   is_global(const Symbol* s);

    // M6.5: attribute a symbol; DeclarationOrigin{} (Unknown) when no attributor -> keep.
    [[nodiscard]] DeclarationOrigin origin_of(const Symbol* sym) const;

    SemanticModel& sema_;
    const IOriginAttributor* attr_ = nullptr;   // M6.5 declaration attribution (optional)
    ProgramModel*  model_ = nullptr;
    std::unordered_map<const Symbol*, std::size_t> fn_index_;
    std::unordered_map<const Symbol*, std::size_t> global_index_;
    std::vector<Symbol*> address_taken_;   // functions used as values (indirect candidates)
};

}  // namespace cdi::analysis
