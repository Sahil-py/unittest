#include "strategy/strategy_engine.h"

#include <cstdio>
#include <cstdlib>

#include <algorithm>
#include <functional>
#include <set>
#include <string>
#include <vector>

namespace cdi::strategy {

using cdi::frontend::TypeKind;
using cdi::frontend::TagKind;
using cdi::frontend::ExprKind;
using cdi::frontend::StmtKind;
using cdi::frontend::Decl;
using cdi::frontend::DeclKind;
using cdi::semantic::Symbol;
using cdi::semantic::SymbolKind;

const char* to_string(TestCategory c) noexcept {
    switch (c) {
        case TestCategory::Boundary:        return "boundary";
        case TestCategory::EquivalenceClass:return "equivalence-class";
        case TestCategory::NullHandling:    return "null-handling";
        case TestCategory::Range:           return "range";
        case TestCategory::ErrorPath:       return "error-path";
        case TestCategory::Branch:          return "branch";
        case TestCategory::Loop:            return "loop";
        case TestCategory::Switch:          return "switch";
        case TestCategory::Dependency:      return "dependency";
        case TestCategory::GlobalState:     return "global-state";
        case TestCategory::FunctionPointer: return "function-pointer";
        case TestCategory::EnumCase:        return "enum-case";
        case TestCategory::BooleanValue:    return "boolean-value";
    }
    return "?";
}
const char* to_string(OracleClass o) noexcept {
    switch (o) {
        case OracleClass::AutomaticallyVerifiable: return "automatically-verifiable";
        case OracleClass::StubDriven:              return "stub-driven";
        case OracleClass::UserAssertionRequired:   return "user-assertion-required";
        case OracleClass::Unknown:                 return "unknown";
    }
    return "?";
}
const char* to_string(ParamRole r) noexcept {
    switch (r) {
        case ParamRole::Scalar:      return "scalar";
        case ParamRole::Pointer:     return "pointer";
        case ParamRole::Enum:        return "enum";
        case ParamRole::Boolean:     return "boolean";
        case ParamRole::Struct:      return "struct";
        case ParamRole::FunctionPtr: return "function-pointer";
        case ParamRole::Unknown:     return "unknown";
    }
    return "?";
}

namespace {

std::string type_text(const Type* t) {
    if (!t) return "?";
    switch (t->kind) {
        case TypeKind::Pointer:   return type_text(t->inner) + "*";
        case TypeKind::Typedef:   return t->name.empty() ? "int" : std::string(t->name);
        case TypeKind::Tag: {
            const char* kw = (t->tag == TagKind::Union) ? "union"
                           : (t->tag == TagKind::Enum)  ? "enum" : "struct";
            return std::string(kw) + " " + (t->name.empty() ? "<anon>" : std::string(t->name));
        }
        case TypeKind::Extension: return std::string(t->name);
        case TypeKind::Array:     return type_text(t->inner) + "[]";
        case TypeKind::Function:  return "fn";
        default: {
            using namespace cdi::frontend;
            std::uint32_t b = t->builtin;
            std::string s;
            if (b & BT_unsigned) s += "unsigned ";
            if (b & BT_void) s += "void";
            else if (b & BT_bool) s += "_Bool";
            else if (b & BT_char) s += "char";
            else if (b & BT_short) s += "short";
            else if (b & BT_longlong) s += "long long";
            else if (b & BT_long) s += "long";
            else if (b & BT_double) s += "double";
            else if (b & BT_float) s += "float";
            else s += "int";
            return s;
        }
    }
}

bool looks_error_name(std::string_view s) {
    auto has = [&](const char* w){ return s.find(w) != std::string_view::npos; };
    return has("ERR") || has("Err") || has("FAIL") || has("Fail") || has("_NOK") || has("INVALID");
}

}  // namespace

const Type* StrategyEngine::strip(const Type* t) const {
    int guard = 0;
    while (t && t->kind == TypeKind::Typedef && t->resolved && t->resolved->type && ++guard < 64)
        t = t->resolved->type;
    return t;
}

// WI-08 SPIKE: the SCALAR members of the struct a pointer parameter points at, as {name, type}.
//
// Only one level deep and only scalar (integer/enum/bool) members: those are the ones a test can
// drive with a plain value token today. Nested structs, arrays, unions and bitfields need the real
// ValueNode tree (WI-08 proper) and are deliberately skipped rather than half-supported - a member
// the harness cannot assign correctly is worse than one it does not offer.
//
// Empty for anything that is not a pointer to a struct/union, so no other parameter shape changes.
std::vector<std::pair<std::string, std::string>>
StrategyEngine::scalar_members_of(const Type* param_type) const {
    std::vector<std::pair<std::string, std::string>> out;
    const Type* pt = strip(param_type);
    if (pt == nullptr || pt->kind != TypeKind::Pointer || pt->inner == nullptr) return out;

    const Type* pointee = strip(pt->inner);
    if (pointee == nullptr || pointee->kind != TypeKind::Tag || pointee->tag == TagKind::Enum)
        return out;

    // The tag's fields: prefer the inline definition, else the Decl semantics resolved it to.
    const Decl* tag = pointee->tag_def != nullptr ? pointee->tag_def : pointee->resolved;
    if (tag == nullptr) return out;

    for (const Decl* f : tag->children) {
        if (f == nullptr || f->kind != DeclKind::Field || f->name.empty()) continue;
        if (f->is_bitfield) continue;                     // needs width-aware assignment (WI-08)
        const Type* ft = strip(f->type);
        if (ft == nullptr) continue;
        const bool is_enum   = ft->kind == TypeKind::Tag && ft->tag == TagKind::Enum;
        const bool is_number = ft->kind == TypeKind::Builtin &&
                               (ft->builtin & cdi::frontend::BT_void) == 0;
        if (!is_enum && !is_number) continue;             // struct/array/union/pointer member: skip
        out.emplace_back(std::string(f->name),
                         f->type ? type_text(f->type) : std::string());
    }
    return out;
}

// The member names a function actually touches through a given base identifier - `st->accumulator`
// contributes "accumulator". Read OR written: a member the function writes is an observable output,
// a member it reads is an input; either way it is relevant. A member that appears NOWHERE in the
// body (like `st->executed` for a function that only touches `accumulator`) is not, and driving it
// spends tests that cannot change the function's behaviour or its coverage. Collected in one pass so
// the WI-08 member requirements are offered only for members the code refers to.
static void collect_member_reads_expr(const Expr* e, const std::string& base,
                                      std::set<std::string>& out) {
    if (e == nullptr) return;
    if (e->kind == ExprKind::Member && e->a != nullptr &&
        e->a->kind == ExprKind::Ident && std::string(e->a->text) == base) {
        out.insert(std::string(e->text));
    }
    collect_member_reads_expr(e->a, base, out);
    collect_member_reads_expr(e->b, base, out);
    collect_member_reads_expr(e->c, base, out);
    for (const Expr* arg : e->list) collect_member_reads_expr(arg, base, out);
}

static void collect_member_reads_stmt(const Stmt* s, const std::string& base,
                                      std::set<std::string>& out) {
    if (s == nullptr) return;
    collect_member_reads_expr(s->expr, base, out);
    collect_member_reads_expr(s->e2, base, out);
    collect_member_reads_expr(s->e3, base, out);
    if (s->decl != nullptr) collect_member_reads_expr(s->decl->init, base, out);
    for (const Stmt* c : s->body) collect_member_reads_stmt(c, base, out);
    collect_member_reads_stmt(s->then_s, base, out);
    collect_member_reads_stmt(s->else_s, base, out);
    collect_member_reads_stmt(s->init, base, out);
}

ParamRole StrategyEngine::role_of(const Type* t, const Symbol** enum_sym_out) const {
    if (enum_sym_out) *enum_sym_out = nullptr;
    const Type* s = strip(t);
    if (!s) return ParamRole::Unknown;
    if (s->kind == TypeKind::Pointer)
        return (s->inner && s->inner->kind == TypeKind::Function) ? ParamRole::FunctionPtr
                                                                  : ParamRole::Pointer;
    if (s->kind == TypeKind::Builtin) {
        using namespace cdi::frontend;
        if (s->builtin & BT_bool) return ParamRole::Boolean;
        if (s->builtin & BT_void) return ParamRole::Unknown;
        return ParamRole::Scalar;
    }
    if (s->kind == TypeKind::Tag) {
        if (s->tag == TagKind::Enum) {
            if (enum_sym_out && s->resolved) *enum_sym_out = sema_.tag_of_decl(s->resolved);
            return ParamRole::Enum;
        }
        return ParamRole::Struct;
    }
    if (s->kind == TypeKind::Extension) return ParamRole::Scalar;
    return ParamRole::Unknown;
}

bool StrategyEngine::is_pointer_type(const Type* t) const {
    const Type* s = strip(t);
    return s && s->kind == TypeKind::Pointer;
}

// Can a test write a concrete value to a location of this type?
//
// THE drivability predicate for the whole engine. It used to be duplicated in the M10 builder
// (as `settable`) and the two copies disagreed: this side stripped typedefs, that side did not.
// Embedded code typedefs almost every enum, so nearly every requirement was judged drivable here
// and undrivable there - and silently collapsed into a single "nominal" test. One authority now.
bool StrategyEngine::assignable(const Type* t) const {
    const Type* s = strip(t);
    if (!s) return false;
    switch (s->kind) {
        case TypeKind::Pointer:   return true;
        case TypeKind::Extension: return true;
        case TypeKind::Builtin:   return (s->builtin & cdi::frontend::BT_void) == 0;
        case TypeKind::Tag:       return s->tag == TagKind::Enum;   // whole aggregates: not yet
        default:                  return false;
    }
}

// Resolve an expression to the location it names, if a test can drive that location.
//
// The ONLY entry point for drivability. It previously meant "is this an Ident that happens to be
// a parameter", so a function taking no parameters - or branching on a global or a context-struct
// member, i.e. most embedded code - produced exactly one test regardless of its real complexity.
//
// Member types are NOT re-derived here: M5 already bound every Member expression to its field
// symbol, so we ask the semantic model rather than walking struct layouts a second time.
// Does this statement contain a `break` that would leave the enclosing loop?
// Nested loops and switches capture their own breaks, so those subtrees are not descended into.
static bool has_loop_break(const Stmt* s) {
    if (!s) return false;
    switch (s->kind) {
        case StmtKind::Break:    return true;
        case StmtKind::While: case StmtKind::DoWhile:
        case StmtKind::For:   case StmtKind::Switch: return false;   // binds their own break
        default: break;
    }
    for (const Stmt* c : s->body) if (has_loop_break(c)) return true;
    return has_loop_break(s->then_s) || has_loop_break(s->else_s);
}

// A loop with no exit: `for(;;)`, `while(1)`, and no break that escapes it. A `return` inside is
// still an exit from the FUNCTION, but the loop itself does not terminate, which is what matters
// when deciding whether "cover 0, 1 and many iterations" is a sensible thing to ask for.
bool StrategyEngine::is_non_terminating(const Stmt* s) const {
    if (!s) return false;
    const Expr* cond = (s->kind == StmtKind::For) ? s->e2 : s->expr;
    bool always_true = (cond == nullptr);
    if (!always_true) { long long v; if (extract_int_const(cond, v) && v != 0) always_true = true; }
    return always_true && !has_loop_break(s->then_s);
}

// Does control leave this statement only by not coming back? True when the subtree ends in a
// non-terminating loop - the shape every halting assert expands to.
bool StrategyEngine::halts(const Stmt* s) const {
    if (!s) return false;
    if ((s->kind == StmtKind::While || s->kind == StmtKind::DoWhile || s->kind == StmtKind::For) &&
        is_non_terminating(s))
        return true;
    for (const Stmt* c : s->body) if (halts(c)) return true;
    return false;
}

// WI-35: record `const` locals initialised from an expression, so a predicate written against the
// local can be traced back to whatever it aliases. See the header for why const is required.
void StrategyEngine::collect_const_aliases(const Stmt* s) {
    if (!s) return;
    if (s->kind == StmtKind::Decl && s->decl) {
        // A declaration STATEMENT is a group: `int a = 1, b = 2;` is one Decl whose `children` are
        // the declarators. The group itself carries no name or type, so the individual variables
        // are only reachable through `children` - checking the group directly finds nothing, which
        // is exactly how the first attempt at this silently recorded zero aliases.
        auto record = [&](const Decl* d) {
            if (!d || !d->init || d->name.empty() || !d->type) return;
            // EVERY initialised local feeds the combination detector (below). It is safe without the
            // const requirement because that detector only ever reads the init to recognise `A + B`
            // and never concludes the local itself is drivable.
            local_inits_.emplace(std::string(d->name), d->init);
            if ((d->type->quals & cdi::frontend::QualBits::Q_const) == 0) return;
            const_aliases_.emplace(std::string(d->name), d->init);
        };
        for (const Decl* c : s->decl->children) record(c);
        record(s->decl);   // tolerate a single-declarator shape too
    }
    for (const Stmt* c : s->body) collect_const_aliases(c);
    collect_const_aliases(s->then_s);
    collect_const_aliases(s->else_s);
    collect_const_aliases(s->init);
}

DrivableRef StrategyEngine::resolve_lvalue(const Expr* e) const {
    DrivableRef r;
    if (!e) return r;
    switch (e->kind) {
        case ExprKind::Paren: return resolve_lvalue(e->a);

        case ExprKind::Ident: {
            const std::string name(e->text);
            if (auto it = param_types_.find(name); it != param_types_.end()) {
                r.kind = TargetKind::Parameter; r.type = it->second; r.text = name;
                break;
            }

            // WI-35: a const local that aliases something drivable IS drivable - through the thing
            // it aliases. Erase the local from the answer and report the real target, because that
            // is what a test has to set.
            //
            // The erase() before recursing is a cycle guard. It cannot happen in valid C (a const
            // local cannot be initialised from itself), but resolve_lvalue is the single drivability
            // authority and must not be capable of unbounded recursion on malformed input.
            if (auto a = const_aliases_.find(name); a != const_aliases_.end()) {
                const Expr* init = a->second;
                auto& mutable_aliases = const_cast<std::unordered_map<std::string, const Expr*>&>(const_aliases_);
                mutable_aliases.erase(a);
                DrivableRef via = resolve_lvalue(init);
                mutable_aliases.emplace(name, init);
                if (via.kind != TargetKind::None) return via;
            }

            auto* fs = sema_.file_scope();
            Symbol* s = fs ? fs->lookup_ordinary(e->text) : nullptr;
            // Only a variable is a location. A function or typedef is not - and an enum constant
            // is a VALUE we compare against, never something to assign to.
            if (!s || s->kind != cdi::semantic::SymbolKind::Variable || s->has_const_value) return r;
            r.kind = TargetKind::Global; r.type = s->type; r.text = name;
            break;
        }

        case ExprKind::Member: {
            const DrivableRef base = resolve_lvalue(e->a);
            if (base.kind == TargetKind::None || e->text.empty()) return r;
            const Symbol* f = sema_.ref_of(const_cast<Expr*>(e));
            if (!f) return r;                       // unresolved field: say nothing rather than guess
            r.kind = base.kind;
            r.text = base.text + (e->arrow ? "->" : ".") + std::string(e->text);
            // A field Symbol does not always carry its own resolved `type`; the type may only be
            // on the declaration that introduced it. Read both before concluding "not drivable" -
            // trusting Symbol::type alone silently made every struct field undrivable.
            // A field Symbol does not always carry its own resolved `type`; fall back to the
            // declaration that introduced it before concluding "not drivable".
            r.type = f->type ? f->type : (f->decl ? f->decl->type : nullptr);
            break;
        }

        // Subscript is deliberately absent. Driving `a[i]` needs array-type handling this module
        // has not verified, and a wrong target would write the wrong memory. Reporting a
        // requirement as undrivable is honest; driving the wrong location is not.
        default: return r;
    }
    r.ok = assignable(r.type);
    return r;
}

bool StrategyEngine::extract_int_const(const Expr* e, long long& out) const {
    if (!e) return false;
    switch (e->kind) {
        case ExprKind::IntLit: {
            // reuse a light parse
            std::string_view t = e->text; long long v = 0; int base = 10; std::size_t i = 0;
            if (t.size() > 1 && t[0]=='0' && (t[1]=='x'||t[1]=='X')) { base=16; i=2; }
            else if (t.size() > 1 && t[0]=='0') { base=8; i=1; }
            for (; i<t.size(); ++i){ char c=t[i]; int d; if(c>='0'&&c<='9')d=c-'0'; else if(c>='a'&&c<='f')d=10+c-'a'; else if(c>='A'&&c<='F')d=10+c-'A'; else break; if(d>=base)break; v=v*base+d; }
            out = v; return true;
        }
        case ExprKind::Paren: return extract_int_const(e->a, out);

        // A CAST around a constant does not change the constant.
        //
        // `( size_t ) 0` is the same threshold as `0`, but without this the whole comparison was
        // discarded and NO boundary requirement was produced - the engine silently lost a branch
        // it was otherwise fully able to drive.
        //
        // This matters far beyond one expression: explicitly-cast constants are the norm in
        // MISRA-influenced embedded C. FreeRTOS writes `( size_t ) 0`, `( TickType_t ) 0`,
        // `( BaseType_t ) pdFALSE` throughout, so this single omission suppressed boundary
        // generation across the corpus.
        //
        // MEASURED, not assumed: `if (n == 0)` produced a drivable boundary requirement while
        // `if (n == (unsigned long) 0)` produced none - identical code but for the cast.
        //
        // Only the VALUE is taken. The cast's type is deliberately ignored here: narrowing is a
        // separate question, and answering it wrongly would be worse than not answering it.
        case ExprKind::Cast: return extract_int_const(e->a, out);
        case ExprKind::Unary:
            if (e->text == "-" && extract_int_const(e->a, out)) { out = -out; return true; }
            if (e->text == "+" && extract_int_const(e->a, out)) { return true; }
            if (e->text == "~" && extract_int_const(e->a, out)) { out = ~out; return true; }
            return false;
        // Constant arithmetic on two constants is still a constant: `-0x7FFFFFFF - 1` is INT32_MIN,
        // the canonical way range guards spell the lower bound. Without folding it the whole
        // comparison was discarded as "not a constant", so the lower-bound branch produced no
        // requirement - the same class of silent loss the Cast case above documents.
        case ExprKind::Binary: {
            long long a = 0, b = 0;
            if (!extract_int_const(e->a, a) || !extract_int_const(e->b, b)) return false;
            if (e->text == "+") { out = a + b; return true; }
            if (e->text == "-") { out = a - b; return true; }
            if (e->text == "*") { out = a * b; return true; }
            return false;
        }
        case ExprKind::Ident: {
            if (Symbol* s = sema_.file_scope()->lookup_ordinary(e->text); s && s->has_const_value) {
                out = s->const_value; return true;
            }
            return false;
        }
        default: return false;
    }
}

//------------------------------------------------------------------------------
void StrategyEngine::plan_parameters(const FunctionInfo& cut, TestPlan& plan) {
    const Type* ft = cut.sym ? cut.sym->type : nullptr;
    if (!ft || ft->kind != TypeKind::Function) return;
    for (const Decl* p : ft->params) {
        if (!p->type) continue;
        if (p->type->kind == TypeKind::Builtin && (p->type->builtin & cdi::frontend::BT_void))
            continue;   // (void)
        param_types_[std::string(p->name)] = p->type;

        ParameterPlan pp;
        pp.name = p->name.empty() ? "arg" : std::string(p->name);
        pp.type_text = type_text(p->type);
        const Symbol* enum_sym = nullptr;
        pp.role = role_of(p->type, &enum_sym);

        TestRequirement req;
        req.inputs = pp.name;
        req.target = pp.name;
        // The other producer of targets. It must reach the same verdict as resolve_lvalue(), so
        // it asks the same predicate rather than assuming a parameter is always drivable (a
        // struct parameter is not).
        req.target_kind = assignable(p->type) ? TargetKind::Parameter : TargetKind::None;
        req.target_type_text = pp.type_text;
        switch (pp.role) {
            case ParamRole::Boolean:
                pp.interesting_values = {"false (0)", "true (1)"};
                req.category = TestCategory::BooleanValue;
                req.description = "exercise both boolean values of '" + pp.name + "'";
                req.rationale = "a boolean parameter has exactly two equivalence classes";
                req.inputs = pp.name + " = {0, 1}";
                req.values = {"0", "1"};
                plan.requirements.push_back(req);
                break;
            case ParamRole::Pointer: {
                pp.interesting_values = {"NULL", "valid pointer"};
                req.category = TestCategory::NullHandling;
                req.description = "null and valid-pointer cases for '" + pp.name + "'";
                req.rationale = "pointer parameters must be tested for NULL handling";
                req.inputs = pp.name + " = {NULL, &valid_object}";
                req.values = {"NULL", "valid"};
                plan.requirements.push_back(req);

                // WI-08 SPIKE: a pointer-to-struct is not just NULL-or-not. Its SCALAR MEMBERS are
                // inputs in their own right, and a boundary that lives on one of them - such as
                // `st->accumulator + arg` overflowing - is unreachable while the object is only ever
                // NULL or zeroed. Emit one requirement per scalar member so the member becomes a
                // drivable target ("st->accumulator"); the builder already passes member paths
                // through, and the renderer materialises the object.
                //
                // But ONLY for members the function actually refers to. A struct commonly has many
                // members; a given function reads a few. Driving the untouched ones ("st->executed"
                // for a function that only uses "st->accumulator") produces tests indistinguishable
                // from nominal - they cannot move behaviour or coverage - which is exactly the bloat
                // that makes a tiny function sprout a dozen tests.
                std::set<std::string> accessed;
                if (cut.decl && cut.decl->body)
                    collect_member_reads_stmt(cut.decl->body, pp.name, accessed);
                for (const auto& [mname, mtype] : scalar_members_of(p->type)) {
                    if (accessed.find(mname) == accessed.end()) continue;
                    TestRequirement mr;
                    mr.category = TestCategory::Boundary;
                    mr.target = pp.name + "->" + mname;
                    mr.target_kind = TargetKind::Parameter;
                    mr.target_type_text = mtype;
                    mr.description = "boundary values for member '" + mr.target + "'";
                    mr.rationale = "a scalar struct member is an input: boundaries on it are "
                                   "unreachable while the object is only NULL or zero-initialised";
                    mr.values = {"0", "2147483647", "-2147483648"};
                    mr.inputs = mr.target + " = {0, INT32_MAX, INT32_MIN}";
                    mr.assertion = "assert return == golden (recorded)";
                    plan.requirements.push_back(mr);
                }
                break;
            }
            case ParamRole::FunctionPtr:
                pp.interesting_values = {"NULL", "stub callback"};
                req.category = TestCategory::FunctionPointer;
                req.description = "function-pointer parameter '" + pp.name + "' (callback)";
                req.rationale = "indirect call target must be provided (stub) and NULL-tested";
                req.inputs = pp.name + " = {NULL, &cdi_stub_callback}";
                req.values = {"NULL"};
                plan.requirements.push_back(req);
                break;
            case ParamRole::Enum:
                if (enum_sym && enum_sym->members) {
                    for (const Symbol* ec : enum_sym->members->members_in_order)
                        pp.interesting_values.push_back(std::string(ec->name));
                }
                req.category = TestCategory::EnumCase;
                req.description = "one case per enumerator of '" + pp.name + "'";
                req.rationale = "enum parameters partition into one equivalence class per value";
                req.inputs = pp.name + " in {" ;
                for (std::size_t i = 0; i < pp.interesting_values.size(); ++i)
                    req.inputs += (i? ", ":"") + pp.interesting_values[i];
                req.inputs += "}";
                req.values = pp.interesting_values;
                plan.requirements.push_back(req);
                break;
            case ParamRole::Scalar:
                pp.interesting_values = {"0", "nominal", "min", "max"};
                req.category = TestCategory::EquivalenceClass;
                req.description = "nominal + range extremes for scalar '" + pp.name + "'";
                req.rationale = "scalar parameters need a nominal and boundary-of-range values";
                req.inputs = pp.name + " = {0, nominal, TYPE_MIN, TYPE_MAX}";
                req.values = {"0", "1", "-1"};
                plan.requirements.push_back(req);
                break;
            case ParamRole::Struct:
                pp.interesting_values = {"zero-initialised", "populated"};
                req.category = TestCategory::EquivalenceClass;
                req.description = "zeroed and populated struct '" + pp.name + "'";
                req.rationale = "aggregate parameters need field population";
                plan.requirements.push_back(req);
                break;
            default:
                plan.unsupported.push_back("parameter '" + pp.name + "' role unknown");
                break;
        }
        plan.parameters.push_back(std::move(pp));
    }
}

//------------------------------------------------------------------------------
// WI-42: is this expression a bitwise-AND, i.e. a mask test rather than a value comparison?
// Returns the `&` expression itself, or nullptr.
const Expr* StrategyEngine::mask_operand(const Expr* e) const {
    if (!e) return nullptr;
    if (e->kind == ExprKind::Paren) return mask_operand(e->a);
    if (e->kind == ExprKind::Binary && e->text == "&") return e;
    return nullptr;
}

// Emit the bit-combination requirement for `lhs & rhs`.
//
// Values are expressed RELATIVE to the mask operand, because that is what makes them meaningful:
// no overlap, one bit of it, exactly it, and a superset of it. Those four separate every
// any-set/all-set predicate that can be written over the pair; {0, MIN, MAX} separates none of them.
void StrategyEngine::emit_mask_requirement(const Expr* and_expr, TestPlan& plan) {
    const DrivableRef lhs = resolve_lvalue(and_expr->a);
    const DrivableRef rhs = resolve_lvalue(and_expr->b);

    // Drive whichever side is a location; prefer the left, which is the value being tested in the
    // conventional spelling `value & mask`.
    const DrivableRef& driven = lhs.ok ? lhs : rhs;
    const DrivableRef& other  = lhs.ok ? rhs : lhs;
    if (!driven.ok) return;

    const std::string mask_text = (other.kind != TargetKind::None) ? other.text : std::string("mask");

    TestRequirement r; r.category = TestCategory::Boundary;
    r.description = "bit combinations for '" + driven.text + " & " + mask_text + "'";
    r.rationale = "mask test, not a range test: '0 & m' is always 0 and 'MAX & m' is always m, so "
                  "range extremes cannot produce the partial-overlap case that distinguishes "
                  "any-bit-set from all-bits-set logic";
    r.inputs = driven.text + " relative to " + mask_text +
               " = {no bits, one bit, exactly the mask, a superset}";
    r.target = driven.text; r.target_kind = driven.kind;
    r.target_type_text = type_text(driven.type);
    // Concrete, compilable values. A non-zero mask must also be set on the other operand for these
    // to mean anything; that is stated in `inputs` rather than guessed at here.
    r.values = {"0", "1", "3", "0xFFu"};
    r.assertion = "assert the mask predicate distinguishes partial from full overlap";
    plan.requirements.push_back(std::move(r));
}

// Peel Paren and Cast wrappers to reach the underlying lvalue/expression. The overflow idiom casts
// each operand - `(int64_t)st->accumulator + (int64_t)arg` - so the '+' operands are Casts that must
// be stripped before resolve_lvalue (which only knows Ident/Member) can see the location.
const Expr* StrategyEngine::strip_paren_cast(const Expr* e) {
    for (int guard = 0; e && guard < 16; ++guard) {
        if (e->kind == ExprKind::Paren || e->kind == ExprKind::Cast) { e = e->a; continue; }
        return e;
    }
    return e;
}

// The `A + B` behind a comparison operand: either the operand IS a sum, or it is a local whose
// initializer is (traced one hop at a time). Bounded against a malformed self-referential init.
const Expr* StrategyEngine::additive_sum_of(const Expr* var) const {
    const Expr* e = strip_paren_cast(var);
    for (int guard = 0; e && guard < 8; ++guard) {
        if (e->kind == ExprKind::Binary && e->text == "+") return e;
        if (e->kind == ExprKind::Ident) {
            auto it = local_inits_.find(std::string(e->text));
            if (it == local_inits_.end()) return nullptr;
            e = strip_paren_cast(it->second);
            continue;
        }
        return nullptr;
    }
    return nullptr;
}

// Emit ONE combination requirement that makes `A + B <op> k` take its TRUE outcome, when both A and
// B are drivable. Returns true if it did. The boundary is clamped into int32 range so each operand
// is a legal value, and split so the int64 sum crosses the threshold: one operand takes the boundary,
// the other the small delta that pushes it over.
bool StrategyEngine::emit_combination_requirement(const Expr* sum, const std::string& op,
                                                  bool const_on_left, long long k, const char* ctx,
                                                  TestPlan& plan) {
    if (!sum) return false;
    const DrivableRef a = resolve_lvalue(strip_paren_cast(sum->a));
    const DrivableRef b = resolve_lvalue(strip_paren_cast(sum->b));
    if (!a.ok || !b.ok) return false;

    // "sum EFFOP k": if the constant sat on the LEFT (`k < sum`), flip the operator to read it as a
    // predicate on the sum.
    std::string effop = op;
    if (const_on_left) {
        if      (effop == "<")  effop = ">";
        else if (effop == "<=") effop = ">=";
        else if (effop == ">")  effop = "<";
        else if (effop == ">=") effop = "<=";
        // == and != are symmetric
    }

    const long long I32_MAX = 2147483647LL, I32_MIN = -2147483648LL;
    long long ka = k; if (ka > I32_MAX) ka = I32_MAX; if (ka < I32_MIN) ka = I32_MIN;
    long long delta;
    if      (effop == ">")  delta = 1;
    else if (effop == ">=") delta = 0;
    else if (effop == "<")  delta = -1;
    else if (effop == "<=") delta = 0;
    else if (effop == "==") delta = 0;
    else if (effop == "!=") delta = 1;
    else return false;   // operator we cannot solve for

    TestRequirement r;
    r.category = TestCategory::Boundary;
    r.description = std::string("overflow boundary of compound ") + ctx + " condition '" +
                    a.text + " + " + b.text + " " + effop + " " + std::to_string(k) + "'";
    r.rationale = "the guarded boundary lives on a SUM of two inputs; no single-input test can cross "
                  "it, so both operands are driven together";
    r.inputs = a.text + " = " + std::to_string(ka) + ", " + b.text + " = " + std::to_string(delta);
    r.assertion = "assert return == golden (recorded)";
    r.combo.push_back(ComboAssignment{a.text, type_text(a.type), std::to_string(ka), a.kind});
    r.combo.push_back(ComboAssignment{b.text, type_text(b.type), std::to_string(delta), b.kind});
    plan.requirements.push_back(std::move(r));
    return true;
}

void StrategyEngine::analyze_condition(const Expr* c, TestPlan& plan, const char* ctx) {
    if (!c) return;
    switch (c->kind) {
        case ExprKind::Paren: analyze_condition(c->a, plan, ctx); return;
        case ExprKind::Unary:
            if (c->text == "!") { ++plan.boolean_exprs; analyze_condition(c->a, plan, ctx); }
            return;
        case ExprKind::Binary: {
            std::string_view op = c->text;
            if (op == "&&" || op == "||") {
                ++plan.boolean_exprs;
                analyze_condition(c->a, plan, ctx);
                analyze_condition(c->b, plan, ctx);
                return;
            }
            const bool relational = (op=="<"||op=="<="||op==">"||op==">=");
            const bool equality   = (op=="=="||op=="!=");
            if (relational || equality) {
                long long k = 0; bool have = false; const Expr* var = nullptr; bool const_on_left = false;
                if (extract_int_const(c->a, k)) { have = true; var = c->b; const_on_left = true; }
                else if (extract_int_const(c->b, k)) { have = true; var = c->a; const_on_left = false; }

                // WI-42: a MASK TEST is not a range test.
                //
                // `( current & wanted )` compared against 0 or against `wanted` is the standard
                // flag-checking idiom. Range extremes cannot exercise it: `0 & x` is always 0 and
                // `MAX & x` is always `x`, so "some bits set but not all" - the ONLY case that
                // separates any-set from all-set logic - is unreachable. The branch gets covered
                // while the logic it guards is never tested, which is the worst kind of green.
                if (const Expr* mask = mask_operand(var); mask != nullptr) {
                    emit_mask_requirement(mask, plan);
                    // fall through: the comparison itself is still worth its usual treatment
                }

                // Resolve the compared expression once: parameters, globals and context-struct
                // members are all just locations, and none of them is special here.
                const DrivableRef ref = resolve_lvalue(var);
                const std::string label = ref.kind != TargetKind::None ? ref.text : std::string("expr");

                // NULL handling: `ptr == 0` / `ptr != 0` where the location is a pointer.
                if (equality && have && k == 0 && ref.ok && is_pointer_type(ref.type)) {
                    TestRequirement r; r.category = TestCategory::NullHandling;
                    r.description = "null check on '" + label + "'";
                    r.rationale = "condition compares a pointer against NULL";
                    r.inputs = label + " = {NULL, valid}";
                    r.target = ref.text; r.target_kind = ref.kind;
                    r.target_type_text = type_text(ref.type);
                    r.values = {"NULL", "valid"};
                    plan.requirements.push_back(std::move(r));
                    return;
                }
                // COMBINATION: the compared value is a SUM of inputs (an overflow/range guard such as
                // `st->accumulator + arg > INT32_MAX`), possibly held in a local. No single-input test
                // crosses it, so drive both operands together. Tried before the plain boundary below,
                // which would otherwise emit an undrivable "boundary on 'expr'" that rides nominal and
                // never reaches the taken branch.
                if (have && !ref.ok) {
                    if (const Expr* sum = additive_sum_of(var)) {
                        if (emit_combination_requirement(sum, std::string(op), const_on_left, k, ctx, plan))
                            return;
                    }
                }

                if (have) {
                    TestRequirement r; r.category = TestCategory::Boundary;
                    r.description = std::string("boundary around ") + ctx + " condition '" +
                                    label + " " + std::string(op) + " " + std::to_string(k) + "'";
                    r.rationale = "relational/equality comparison against a constant - test on and "
                                  "either side of the threshold";
                    r.inputs = "value in {" + std::to_string(k-1) + ", " + std::to_string(k) +
                               ", " + std::to_string(k+1) + "}";
                    if (ref.ok) {
                        r.target = ref.text; r.target_kind = ref.kind;
                        r.target_type_text = type_text(ref.type);
                        r.values = {std::to_string(k-1), std::to_string(k), std::to_string(k+1)};
                    }
                    plan.requirements.push_back(std::move(r));
                    return;
                }
            }
            // A comparison we can't pin to a constant: still a branch to cover both ways.
            TestRequirement r; r.category = TestCategory::Branch;
            r.description = std::string(ctx) + " condition (both outcomes)";
            r.rationale = "branch coverage: exercise the true and false paths";
            plan.requirements.push_back(std::move(r));
            return;
        }
        // `if (x)` / `if (ctx.flag)` - a location used directly as a condition.
        case ExprKind::Ident:
        case ExprKind::Member: {
            const DrivableRef ref = resolve_lvalue(c);
            const std::string label = ref.kind != TargetKind::None ? ref.text : std::string(c->text);
            if (ref.ok && is_pointer_type(ref.type)) {   // `if (ptr)`
                TestRequirement r; r.category = TestCategory::NullHandling;
                r.description = "truthiness/NULL of pointer '" + label + "'";
                r.rationale = "pointer used directly as a condition";
                r.inputs = label + " = {NULL, valid}";
                r.target = ref.text; r.target_kind = ref.kind;
                r.target_type_text = type_text(ref.type);
                r.values = {"NULL", "valid"};
                plan.requirements.push_back(std::move(r));
            } else {
                TestRequirement r; r.category = TestCategory::Branch;
                r.description = "flag '" + label + "' true/false";
                r.rationale = "value used directly as a condition";
                if (ref.ok) {
                    r.inputs = label + " = {0, 1}";
                    r.target = ref.text; r.target_kind = ref.kind;
                    r.target_type_text = type_text(ref.type);
                    r.values = {"0", "1"};
                }
                plan.requirements.push_back(std::move(r));
            }
            return;
        }
        default: {
            TestRequirement r; r.category = TestCategory::Branch;
            r.description = std::string(ctx) + " condition (both outcomes)";
            r.rationale = "branch coverage";
            plan.requirements.push_back(std::move(r));
            return;
        }
    }
}

void StrategyEngine::walk_stmt(const Stmt* s, TestPlan& plan) {
    if (!s) return;
    switch (s->kind) {
        case StmtKind::Compound: for (const Stmt* it : s->body) walk_stmt(it, plan); return;
        case StmtKind::If:
            // WI-36: an `if` whose taken side never returns is a defensive guard, not a decision
            // the author is asking us to exercise both ways. Its CONDITION is still analysed -
            // `configASSERT(ptr)` is where the only null-check requirement often comes from - but
            // it is counted separately so coverage denominators stay meaningful.
        {
            const bool guard = halts(s->then_s) && s->else_s == nullptr;
            if (guard) ++plan.defensive_branches; else ++plan.branches;
            analyze_condition(s->expr, plan, "if");
            // The halt itself is scaffolding only because it is INSIDE the guard. A bare `for(;;)`
            // elsewhere is a task main loop - non-terminating, but authored - and calling it
            // defensive would be just as wrong as calling the assert's loop functional.
            const bool outer = in_defensive_;
            in_defensive_ = in_defensive_ || guard;
            walk_stmt(s->then_s, plan);
            in_defensive_ = outer;
            walk_stmt(s->else_s, plan);
            return;
        }
        case StmtKind::While:
        case StmtKind::DoWhile: {
            analyze_condition(s->expr, plan, "loop");
            // "Cover 0, 1 and many iterations" is meaningless for a loop that never terminates.
            // Emitting it anyway was actively misleading: VAL-02 flagged exactly this requirement
            // generated for the `for(;;)` inside a configASSERT.
            if (is_non_terminating(s)) {
                if (in_defensive_) ++plan.defensive_loops; else ++plan.loops;
                walk_stmt(s->then_s, plan); return;
            }
            ++plan.loops;
            TestRequirement r; r.category = TestCategory::Loop;
            r.description = "loop iteration counts";
            r.rationale = "cover 0, 1, and many iterations of the loop";
            r.inputs = "drive loop condition to {0, 1, N} iterations";
            plan.requirements.push_back(std::move(r));
            walk_stmt(s->then_s, plan);
            return;
        }
        case StmtKind::For: {
            analyze_condition(s->e2, plan, "loop");
            if (is_non_terminating(s)) {
                if (in_defensive_) ++plan.defensive_loops; else ++plan.loops;
                walk_stmt(s->then_s, plan); return;
            }
            ++plan.loops;
            TestRequirement r; r.category = TestCategory::Loop;
            r.description = "for-loop iteration counts";
            r.rationale = "cover 0, 1, and many iterations";
            r.inputs = "drive loop bound to {0, 1, N}";
            plan.requirements.push_back(std::move(r));
            walk_stmt(s->then_s, plan);
            return;
        }
        case StmtKind::Switch: {
            ++plan.switches;
            // WI-40: gather labels, and note which ones FALL THROUGH to the next label.
            //
            // A label with an empty body shares the body of the label after it, so the two are one
            // OUTCOME, not two. FreeRTOS timers.c groups 9 labels into 5 outcomes; generating a
            // test per label produced 10 tests for exactly the coverage 5 give. Correct, but twice
            // the tests to run, review and maintain forever - and on a real ECU that multiplies.
            //
            // The grouped labels are still reported in the rationale: they are a real fact about
            // the code, and a reviewer deciding whether the grouping is safe needs to see them.
            std::vector<std::pair<std::string, bool>> labels;   // (value, falls through to next)
            bool has_default = false;
            std::function<void(const Stmt*)> scan = [&](const Stmt* b){
                if (!b) return;
                if (b->kind == StmtKind::Case) {
                    long long v;
                    std::string txt = extract_int_const(b->expr, v) ? std::to_string(v)
                                                                    : std::string("case");
                    const Stmt* body = b->then_s;
                    const bool falls = body && (body->kind == StmtKind::Case ||
                                                body->kind == StmtKind::Default);
                    labels.emplace_back(std::move(txt), falls);
                    scan(b->then_s);
                } else if (b->kind == StmtKind::Default) { has_default = true; scan(b->then_s); }
                else if (b->kind == StmtKind::Compound) { for (const Stmt* it : b->body) scan(it); }
                else { scan(b->then_s); scan(b->else_s); scan(b->init); }
            };
            scan(s->then_s);

            // One representative per outcome: the label that actually owns the body.
            std::vector<std::string> cases;
            for (const auto& [txt, falls] : labels) if (!falls) cases.push_back(txt);
            if (cases.empty()) for (const auto& [txt, falls] : labels) cases.push_back(txt);

            TestRequirement r; r.category = TestCategory::Switch;
            r.description = "one test per switch outcome" + std::string(has_default ? " + default" : "");
            r.rationale = "switch coverage: each distinct case body and the default path";
            if (labels.size() > cases.size()) {
                r.rationale += " (" + std::to_string(labels.size()) + " labels share " +
                               std::to_string(cases.size()) + " bodies via fall-through; labels: ";
                for (std::size_t i = 0; i < labels.size(); ++i)
                    r.rationale += (i ? ", " : "") + labels[i].first;
                r.rationale += ")";
            }
            r.inputs = "selector in {";
            for (std::size_t i=0;i<cases.size();++i) r.inputs += (i?", ":"") + cases[i];
            r.inputs += has_default ? (cases.empty()?"":", ") + std::string("default") : "";
            r.inputs += "}";
            // Drivable when the selector resolves to a location: set it to each case value.
            // A switch on `ctx.state` is the common embedded shape and used to yield nothing.
            if (const DrivableRef sel = resolve_lvalue(s->expr); sel.ok) {
                r.target = sel.text; r.target_kind = sel.kind;
                r.target_type_text = type_text(sel.type);
                r.values = cases;
            }
            plan.requirements.push_back(std::move(r));
            walk_stmt(s->then_s, plan);
            return;
        }
        case StmtKind::Case:
        case StmtKind::Default:
        case StmtKind::Label:
            walk_stmt(s->then_s, plan);
            return;
        case StmtKind::Return: {
            // Error-path heuristic: returning a negative literal or an error-named constant.
            if (s->expr) {
                long long v;
                bool neg = extract_int_const(s->expr, v) && v < 0;
                bool errname = s->expr->kind == ExprKind::Ident && looks_error_name(s->expr->text);
                if (neg || errname) {
                    ++plan.error_paths;
                    TestRequirement r; r.category = TestCategory::ErrorPath;
                    r.description = "error return path";
                    r.rationale = "function returns an error indication - drive inputs/stubs to reach it";
                    r.assertion = "assert the error code is returned";
                    plan.requirements.push_back(std::move(r));
                }
            }
            return;
        }
        default: return;
    }
}

//------------------------------------------------------------------------------
void StrategyEngine::classify_oracle(const FunctionInfo& cut, TestPlan& plan) {
    // Hardware/volatile touch: any read/written global that is volatile-qualified.
    bool touches_hw = false;
    auto volatile_q = [](const Symbol* g){ return g && g->type && (g->type->quals & cdi::frontend::Q_volatile); };
    for (Symbol* g : cut.reads_globals)  if (volatile_q(g)) touches_hw = true;
    for (Symbol* g : cut.writes_globals) if (volatile_q(g)) touches_hw = true;

    const bool has_external = !plan.external_deps.empty();
    const bool has_output = plan.has_return || !plan.global_outputs.empty();

    // CARRIED STATE breaks determinism, and saying otherwise is worse than saying nothing.
    //
    // A variable this function both reads and writes survives the call, so the same inputs and the
    // same stub configuration produce a DIFFERENT result next time. `prvSampleTimeNow` compares the
    // tick against a `static TickType_t xLastTime` it then updates: a golden baseline recorded on
    // the first call fails on the second, and the failure looks like a flaky test rather than an
    // unreset fixture.
    //
    // Function-scope statics are the dangerous case: they are invisible at file scope, so a harness
    // author has no way to know they need resetting unless the plan says so.
    std::vector<std::string> carried;
    for (Symbol* r : cut.reads_globals)
        for (Symbol* w : cut.writes_globals)
            if (r == w) { carried.push_back(std::string(r->name)); break; }

    if (!plan.unsupported.empty() && plan.parameters.empty() && plan.requirements.empty()) {
        plan.oracle = OracleClass::Unknown;
        plan.oracle_reason = "the function could not be analysed (unresolved structure/types)";
    } else if (touches_hw) {
        plan.oracle = OracleClass::UserAssertionRequired;
        plan.oracle_reason = "reads/writes volatile (hardware/SFR) state; expected values require "
                             "domain knowledge, so assertions must be user-provided";
    } else if (has_external) {
        plan.oracle = OracleClass::StubDriven;
        plan.oracle_reason = "output depends on " + std::to_string(plan.external_deps.size()) +
                             " external call(s); results are deterministic ONCE the stubs are "
                             "configured, so assertions are parameterised by stub returns";
    } else if (has_output) {
        plan.oracle = OracleClass::AutomaticallyVerifiable;
        plan.oracle_reason = "no external dependencies and a deterministic observable output "
                             "(return and/or global writes); a record-and-replay (golden) "
                             "assertion can be generated automatically";
    } else {
        plan.oracle = OracleClass::UserAssertionRequired;
        plan.oracle_reason = "no observable output (void return, no global writes); the side "
                             "effect to check must be specified by the user";
    }

    // The classification above is about WHERE the answer comes from. This is about whether the
    // answer is stable at all - so it qualifies whatever was decided, never overrides it.
    if (!carried.empty()) {
        plan.oracle_reason += ". CARRIED STATE: ";
        for (std::size_t i = 0; i < carried.size(); ++i) plan.oracle_reason += (i ? ", " : "") + carried[i];
        plan.oracle_reason += " is both read and written, so the result depends on previous calls - "
                              "the test must reset it or fix the call order, and a golden baseline "
                              "recorded on the first call will not replay on the second";
        // A recorded baseline is only reproducible if the state is reset. Promoting this to a user
        // decision is the honest answer: we cannot reset a function-scope static from outside.
        if (plan.oracle == OracleClass::AutomaticallyVerifiable)
            plan.oracle = OracleClass::UserAssertionRequired;
    }
}

//------------------------------------------------------------------------------
// Two producers can ask for the SAME test: a pointer parameter emits a null-handling requirement
// ("pointer params must be NULL-tested"), and the `if (st == 0)` condition emits another
// ("condition compares a pointer against NULL"). Same target, same values, same test - counted and
// rendered twice. Collapse requirements that would generate an identical test, keyed on what
// actually drives one: category + target + values (+ stubs). The FIRST is kept, so the more
// descriptive parameter-level requirement wins over the condition-level restatement. Requirements
// that drive nothing distinct (no target and no values, e.g. an error-path note) are never merged
// away - they carry intent a later phase reads even when they spawn no input tuple of their own.
static void deduplicate_requirements(TestPlan& plan) {
    std::set<std::string> seen;
    std::vector<TestRequirement> kept;
    kept.reserve(plan.requirements.size());
    for (auto& r : plan.requirements) {
        if (r.target.empty() && r.values.empty()) {   // nothing to collapse on
            kept.push_back(std::move(r));
            continue;
        }
        std::string key = std::to_string(static_cast<int>(r.category)) + '|' + r.target + '|' + r.stubs;
        for (const std::string& v : r.values) { key += '\x1f'; key += v; }
        if (seen.insert(key).second) {
            kept.push_back(std::move(r));
        }
    }
    plan.requirements = std::move(kept);
}

TestPlan StrategyEngine::analyze(const FunctionInfo& cut, StrategyStats& stats) {
    param_types_.clear();
    const_aliases_.clear();
    local_inits_.clear();
    in_defensive_ = false;
    TestPlan plan;
    plan.cut = cut.sym;
    plan.function = cut.sym ? std::string(cut.sym->name) : "?";
    ++stats.functions_analyzed;

    // Return / globals / externals.
    const Type* ft = cut.sym ? cut.sym->type : nullptr;
    if (ft && ft->kind == TypeKind::Function && ft->inner)
        plan.has_return = !(ft->inner->kind == TypeKind::Builtin &&
                            (ft->inner->builtin & cdi::frontend::BT_void));
    for (Symbol* g : cut.reads_globals)  plan.global_inputs.push_back(std::string(g->name));
    for (Symbol* g : cut.writes_globals) plan.global_outputs.push_back(std::string(g->name));

    std::vector<std::string> ext_seen;
    for (const auto& site : cut.call_sites) {
        std::string name;
        if (site.callee && !site.callee->defined) name = std::string(site.callee->name);
        else if (!site.callee && site.call && site.call->a &&
                 site.call->a->kind == ExprKind::Ident) name = std::string(site.call->a->text);
        else if (site.indirect) name = "<indirect call>";
        if (name.empty()) continue;
        if (std::find(plan.external_deps.begin(), plan.external_deps.end(), name) == plan.external_deps.end())
            plan.external_deps.push_back(name);
    }

    plan_parameters(cut, plan);

    // Aliases must be known BEFORE the body is walked: walk_stmt resolves drivability as it goes,
    // and a predicate on a local is only traceable if the alias is already recorded.
    if (cut.decl && cut.decl->body) {
        collect_const_aliases(cut.decl->body);
        walk_stmt(cut.decl->body, plan);
    }

    // Dependency + global-state requirements.
    for (const auto& ext : plan.external_deps) {
        TestRequirement r; r.category = TestCategory::Dependency;
        r.description = "stub '" + ext + "' and observe/verify the interaction";
        r.rationale = "external dependency must be stubbed to isolate the unit";
        r.stubs = ext;
        r.assertion = "assert call count / arguments of '" + ext + "'";
        plan.requirements.push_back(std::move(r));
    }
    for (const auto& g : plan.global_outputs) {
        TestRequirement r; r.category = TestCategory::GlobalState;
        r.description = "verify global side effect on '" + g + "'";
        r.rationale = "the function writes global state that a test should assert";
        r.assertion = "assert value of '" + g + "' after the call";
        plan.requirements.push_back(std::move(r));
    }

    classify_oracle(cut, plan);

    // Fill assertion text where not set, from the oracle classification.
    for (auto& r : plan.requirements) {
        if (!r.assertion.empty()) continue;
        switch (plan.oracle) {
            case OracleClass::AutomaticallyVerifiable: r.assertion = "assert return == golden (recorded)"; break;
            case OracleClass::StubDriven:              r.assertion = "assert output given configured stub returns"; break;
            case OracleClass::UserAssertionRequired:   r.assertion = "user assertion required"; break;
            default:                                   r.assertion = "unknown"; break;
        }
    }

    deduplicate_requirements(plan);

    // Stats.
    ++stats.plans_generated;
    stats.requirements += plan.requirements.size();
    stats.branches += plan.branches;
    stats.boundary_opportunities += plan.boundary_opportunities();
    stats.switches += plan.switches;
    stats.loops += plan.loops;
    stats.unsupported += plan.unsupported.size();
    for (const auto& r : plan.requirements) {
        if (r.category == TestCategory::EnumCase) ++stats.enum_cases;
        if (r.category == TestCategory::NullHandling) ++stats.null_checks;
    }
    switch (plan.oracle) {
        case OracleClass::AutomaticallyVerifiable: ++stats.oracle_auto; break;
        case OracleClass::StubDriven:              ++stats.oracle_stub; break;
        case OracleClass::UserAssertionRequired:   ++stats.oracle_user; break;
        default:                                   ++stats.oracle_unknown; break;
    }
    return plan;
}

}  // namespace cdi::strategy

