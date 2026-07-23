// strategy/strategy_engine.h - derive a TestPlan for a function-under-test (M8).
//
// Reads the semantic model + program analysis + the CUT's AST and extracts test requirements:
// boundary candidates from relational conditions, switch cases, null checks, enum/boolean
// parameters, loops, error paths, stub interactions, and global state - then classifies the
// oracle. Produces a TestPlan; generates NO test code (that is the next milestone).

#pragma once

#include "analysis/program_model.h"
#include "frontend/ast.h"
#include "semantic/semantic_model.h"
#include "strategy/test_plan.h"

#include <unordered_map>

namespace cdi::strategy {

using cdi::semantic::SemanticModel;
using cdi::analysis::ProgramModel;
using cdi::frontend::Type;
using cdi::frontend::Expr;
using cdi::frontend::Stmt;

// A resolved, assignable location: something a test can actually write to before calling the CUT.
// Produced ONLY by StrategyEngine::resolve_lvalue.
struct DrivableRef {
    bool        ok   = false;                // resolved AND assignable - the drivability verdict
    TargetKind  kind = TargetKind::None;     // Parameter | Global (None: did not resolve)
    std::string text;                        // "speed", "sccm_context.state", "cfg->mode"
    const Type* type = nullptr;              // type of the whole lvalue, not of its base
};

class StrategyEngine {
public:
    StrategyEngine(SemanticModel& sema, ProgramModel& prog) : sema_(sema), prog_(prog) {}

    // Build a plan for one CUT. `stats` is accumulated across calls.
    [[nodiscard]] TestPlan analyze(const FunctionInfo& cut, StrategyStats& stats);

private:
    void plan_parameters(const FunctionInfo& cut, TestPlan& plan);
    void walk_stmt(const Stmt* s, TestPlan& plan);
    void analyze_condition(const Expr* cond, TestPlan& plan, const char* ctx);
    void classify_oracle(const FunctionInfo& cut, TestPlan& plan);

    ParamRole role_of(const Type* t, const cdi::semantic::Symbol** enum_sym_out) const;

    // WI-08 SPIKE: scalar members {name, type} of the struct a pointer parameter points at, so a
    // member can be driven as its own input. Empty for any non-pointer-to-struct parameter.
    std::vector<std::pair<std::string, std::string>> scalar_members_of(const Type* param_type) const;
    const Type* strip(const Type* t) const;     // typedef -> underlying
    bool extract_int_const(const Expr* e, long long& out) const;

    // The single drivability authority. Everything that asks "can a test set this?" comes here.
    DrivableRef resolve_lvalue(const Expr* e) const;
    bool assignable(const Type* t) const;
    bool is_pointer_type(const Type* t) const;

    // WI-35. Locals that are a CONST alias of something a test can drive.
    //
    //     StreamBuffer_t * const pxStreamBuffer = xStreamBuffer;   // stream_buffer.c:732
    //     const TickType_t xValueOfInsertion = pxNewListItem->xItemValue;   // list.c:143
    //
    // Predicates are then written against the local, not the parameter, and the whole condition
    // reported as non-drivable - despite being perfectly drivable through the parameter it aliases.
    // The `T * const local = param;` idiom is pervasive in FreeRTOS and in MISRA-influenced code
    // generally, so this silently suppressed drivability across the corpus.
    //
    // ONLY const-qualified locals are recorded. Without const there may be a later assignment, and
    // driving the parameter would no longer control the local - a wrong "drivable" verdict is worse
    // than a missing one, because it produces a test that cannot fail for the reason it claims.
    void collect_const_aliases(const Stmt* s);

    // Combination reasoning: an overflow/sum guard tests a LOCAL that holds `A + B`
    //     int64_t r = (int64_t)st->accumulator + (int64_t)arg;
    //     if (r > INT32_MAX || r < INT32_MIN) ...
    // No single-input test reaches the taken branch - MAX + 0 is still in range - so the outcome is
    // covered only by driving BOTH operands at once. `local_inits_` records EVERY initialised local
    // (const or not) so a predicate on `r` can be traced back to its defining expression; it is used
    // ONLY by the additive-combination detector, which is conservative (it fires only when the init
    // is `A + B` and both operands resolve to drivable locations), so a later reassignment of the
    // local cannot produce a wrong "drivable" verdict the way it could for resolve_lvalue.
    const Expr* additive_sum_of(const Expr* var) const;   // `A + B` behind a local/paren/cast, or null
    static const Expr* strip_paren_cast(const Expr* e);   // peel Paren/Cast to the underlying lvalue
    bool emit_combination_requirement(const Expr* sum, const std::string& op, bool const_on_left,
                                      long long k, const char* ctx, TestPlan& plan);

    // WI-36 - structural recognition of defensive scaffolding. See TestPlan::defensive_branches.
    bool is_non_terminating(const Stmt* s) const;   // for(;;) / while(1) with no escaping break
    bool halts(const Stmt* s) const;                // subtree ends in a non-terminating loop

    // WI-42 - mask tests need bit COMBINATIONS, not range extremes.
    const Expr* mask_operand(const Expr* e) const;
    void emit_mask_requirement(const Expr* and_expr, TestPlan& plan);

    SemanticModel& sema_;
    ProgramModel&  prog_;
    std::unordered_map<std::string, const Type*> param_types_;   // for the current CUT
    std::unordered_map<std::string, const Expr*> const_aliases_; // local name -> its initializer
    std::unordered_map<std::string, const Expr*> local_inits_;    // ANY inited local -> its init (combo)
    bool in_defensive_ = false;   // walking inside a halting guard (WI-36)
};

}  // namespace cdi::strategy
