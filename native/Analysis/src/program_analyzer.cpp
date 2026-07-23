#include "analysis/program_analyzer.h"

#include <algorithm>
#include <string>
#include <unordered_set>

namespace cdi::analysis {

using cdi::frontend::DeclKind;
using cdi::frontend::StmtKind;
using cdi::frontend::ExprKind;
using cdi::frontend::TypeKind;
using cdi::semantic::SymbolKind;

namespace {

// ---- CFG construction from the AST (structured control flow + goto/label). ----
struct CfgBuilder {
    Cfg& cfg;
    std::uint32_t cur = 0;
    std::uint32_t exit = 0;
    std::vector<std::uint32_t> break_tgt, continue_tgt;
    std::unordered_map<std::string, std::uint32_t> labels;
    std::vector<std::pair<std::uint32_t, std::string>> gotos;
    int guard = 0;

    explicit CfgBuilder(Cfg& c) : cfg(c) {
        cfg.entry = new_block();
        cur = cfg.entry;
        exit = new_block();
        cfg.blocks[exit].is_exit = true;
    }
    std::uint32_t new_block() {
        auto id = static_cast<std::uint32_t>(cfg.blocks.size());
        cfg.blocks.push_back(BasicBlock{});
        cfg.blocks.back().id = id;
        return id;
    }
    void edge(std::uint32_t a, std::uint32_t b) {
        auto& v = cfg.blocks[a].succ;
        if (std::find(v.begin(), v.end(), b) == v.end()) v.push_back(b);
    }
    void emit(const Stmt* s) { cfg.blocks[cur].stmts.push_back(const_cast<Stmt*>(s)); }

    void build(const Stmt* s) {
        if (!s || ++guard > 500000) return;
        switch (s->kind) {
            case StmtKind::Compound:
                for (const Stmt* it : s->body) build(it);
                return;
            case StmtKind::If: {
                std::uint32_t cond = cur; emit(s);
                std::uint32_t then_b = new_block(); edge(cond, then_b);
                cur = then_b; build(s->then_s); std::uint32_t then_end = cur;
                std::uint32_t join = new_block();
                if (s->else_s) {
                    std::uint32_t else_b = new_block(); edge(cond, else_b);
                    cur = else_b; build(s->else_s); edge(cur, join);
                } else {
                    edge(cond, join);
                }
                edge(then_end, join);
                cur = join;
                return;
            }
            case StmtKind::While: {
                std::uint32_t cond = new_block(); edge(cur, cond); emit_in(cond, s);
                std::uint32_t body = new_block(), ex = new_block();
                edge(cond, body); edge(cond, ex);
                break_tgt.push_back(ex); continue_tgt.push_back(cond);
                cur = body; build(s->then_s); edge(cur, cond);
                break_tgt.pop_back(); continue_tgt.pop_back();
                cur = ex; return;
            }
            case StmtKind::DoWhile: {
                std::uint32_t body = new_block(); edge(cur, body);
                std::uint32_t cond = new_block(), ex = new_block();
                break_tgt.push_back(ex); continue_tgt.push_back(cond);
                cur = body; build(s->then_s); edge(cur, cond);
                edge(cond, body); edge(cond, ex);
                break_tgt.pop_back(); continue_tgt.pop_back();
                cur = ex; return;
            }
            case StmtKind::For: {
                if (s->init) build(s->init);          // init in current block
                std::uint32_t cond = new_block(); edge(cur, cond);
                std::uint32_t body = new_block(), ex = new_block();
                edge(cond, body); edge(cond, ex);
                break_tgt.push_back(ex); continue_tgt.push_back(cond);
                cur = body; build(s->then_s); edge(cur, cond);
                break_tgt.pop_back(); continue_tgt.pop_back();
                cur = ex; return;
            }
            case StmtKind::Switch: {
                std::uint32_t head = cur; emit(s);
                std::uint32_t body = new_block(), ex = new_block();
                edge(head, body); edge(head, ex);   // ex covers the no-match / default-less path
                break_tgt.push_back(ex);
                cur = body; build(s->then_s); edge(cur, ex);
                break_tgt.pop_back();
                cur = ex; return;
            }
            case StmtKind::Case:
            case StmtKind::Default: {
                std::uint32_t lb = new_block(); edge(cur, lb); cur = lb;
                build(s->then_s); return;
            }
            case StmtKind::Label: {
                std::uint32_t lb = new_block(); edge(cur, lb);
                labels[std::string(s->name)] = lb; cur = lb;
                build(s->then_s); return;
            }
            case StmtKind::Goto:
                emit(s); gotos.emplace_back(cur, std::string(s->name)); cur = new_block();
                return;
            case StmtKind::Break:
                emit(s); if (!break_tgt.empty()) edge(cur, break_tgt.back()); cur = new_block();
                return;
            case StmtKind::Continue:
                emit(s); if (!continue_tgt.empty()) edge(cur, continue_tgt.back()); cur = new_block();
                return;
            case StmtKind::Return:
                emit(s); edge(cur, exit); cur = new_block();
                return;
            default:
                emit(s); return;   // Expr / Decl / Empty / Asm
        }
    }
    void emit_in(std::uint32_t b, const Stmt* s) { cfg.blocks[b].stmts.push_back(const_cast<Stmt*>(s)); }

    void finish() {
        for (auto& [from, name] : gotos) {
            auto it = labels.find(name);
            edge(from, it != labels.end() ? it->second : exit);
        }
        // A block that falls off the end reaches the exit.
        if (cur != exit && cfg.blocks[cur].succ.empty()) edge(cur, exit);
    }
};

External::Origin classify_origin(std::string_view n) {
    static const std::unordered_set<std::string_view> stdlib = {
        "memcpy","memmove","memset","memcmp","strcpy","strncpy","strcmp","strncmp","strlen",
        "strcat","strncat","strchr","strstr","malloc","free","calloc","realloc","printf",
        "sprintf","snprintf","fprintf","puts","putchar","abs","labs","atoi","atol","qsort",
        "bsearch","rand","srand","exit","abort","assert",
    };
    if (stdlib.count(n)) return External::Origin::StdLib;
    if (n.rfind("Ifx", 0) == 0 || n.rfind("IFX", 0) == 0 || n.rfind("__", 0) == 0)
        return External::Origin::Toolchain;
    return External::Origin::Project;
}

}  // namespace

//------------------------------------------------------------------------------
// Global STATE, which is not the same question as global SCOPE.
//
// What matters to a test is storage duration: anything that outlives a call carries values into the
// next one and must be set up and reset. A `static` declared inside a function does exactly that -
// it is merely invisible from outside. Judging by scope alone reported such functions as having no
// global access, so an oracle could claim determinism for a function that has none.
bool ProgramAnalyzer::is_global(const Symbol* s) {
    if (!s || s->kind != SymbolKind::Variable || !s->owner) return false;
    if (s->owner->kind == cdi::semantic::Scope::Kind::File) return true;
    return s->decl && (s->decl->storage & cdi::frontend::StorageBits::SC_static) != 0;
}
FunctionInfo* ProgramAnalyzer::fn_of(const Symbol* s) {
    auto it = fn_index_.find(s); return it == fn_index_.end() ? nullptr : &model_->functions[it->second];
}
GlobalInfo* ProgramAnalyzer::global_of(const Symbol* s) {
    auto it = global_index_.find(s); return it == global_index_.end() ? nullptr : &model_->globals[it->second];
}

void ProgramAnalyzer::index_symbols(ProgramModel& model) {
    using cdi::frontend::StorageBits;
    for (const auto& [name, sym] : sema_.file_scope()->ordinary) {
        // M6.5: attribute once; a Toolchain (compiler/system-header) declaration is not the user's
        // program and does not enter the model. Unknown (no attributor / no linemarkers) is kept.
        const DeclarationOrigin org = origin_of(sym);
        if (org.is_toolchain()) continue;

        if (sym->kind == SymbolKind::Function) {
            FunctionInfo fi;
            fi.sym = sym; fi.decl = sym->decl; fi.defined = sym->defined;
            fn_index_[sym] = model.functions.size();
            model.functions.push_back(std::move(fi));
            if (sym->defined) ++model.stats.functions_defined; else ++model.stats.functions_declared;
        } else if (sym->kind == SymbolKind::Variable && is_global(sym)) {
            GlobalInfo gi;
            gi.sym = sym;
            gi.decl_origin = org;
            const bool ext = sym->decl && (sym->decl->storage & StorageBits::SC_extern);
            gi.defined = sym->decl && (sym->decl->init != nullptr || !ext);
            global_index_[sym] = model.globals.size();
            model.globals.push_back(std::move(gi));
            ++model.stats.globals;
        }
    }
}

//------------------------------------------------------------------------------
void ProgramAnalyzer::record_ref(Symbol* s, FunctionInfo* fi, bool write_ctx, const Expr* at) {
    (void)at;
    if (!is_global(s)) return;
    GlobalInfo* gi = global_of(s);

    // Block-scope statics are registered HERE, on first reference, rather than in index_symbols -
    // that pass walks the file scope, which by definition cannot see them. Registering lazily also
    // means only statics the code actually touches enter the model.
    if (!gi && s->owner && s->owner->kind != cdi::semantic::Scope::Kind::File) {
        GlobalInfo ngi;
        ngi.sym = s;
        ngi.defined = true;                 // a function-scope static is always a definition
        ngi.function_scope = true;
        ngi.owner_function = fi ? fi->sym : nullptr;
        ngi.decl_origin = origin_of(s);
        global_index_[s] = model_->globals.size();
        model_->globals.push_back(std::move(ngi));
        ++model_->stats.globals;
        gi = &model_->globals.back();
    }
    if (!gi) return;
    ++model_->stats.global_refs;
    auto add_unique = [](std::vector<Symbol*>& v, Symbol* x) {
        if (std::find(v.begin(), v.end(), x) == v.end()) v.push_back(x);
    };
    if (write_ctx) {
        ++model_->stats.global_writes;
        if (fi) { add_unique(gi->writers, fi->sym); add_unique(fi->writes_globals, s); }
    } else {
        ++model_->stats.global_reads;
        if (fi) { add_unique(gi->readers, fi->sym); add_unique(fi->reads_globals, s); }
    }
}

void ProgramAnalyzer::walk_expr(const Expr* e, FunctionInfo* fi, bool write_ctx) {
    if (!e) return;
    switch (e->kind) {
        case ExprKind::Ident: {
            Symbol* s = sema_.ref_of(e);
            if (!s) return;
            if (s->kind == SymbolKind::Function) {
                // A function used as a VALUE (not a callee) -> its address is taken.
                if (std::find(address_taken_.begin(), address_taken_.end(), s) == address_taken_.end())
                    address_taken_.push_back(s);
                if (FunctionInfo* f = fn_of(s)) f->address_taken = true;
            } else {
                record_ref(s, fi, write_ctx, e);
            }
            return;
        }
        case ExprKind::Call: {
            const Expr* callee = e->a;
            CallSite site; site.call = e;
            if (callee && callee->kind == ExprKind::Ident) {
                Symbol* cs = sema_.ref_of(callee);
                if (cs && cs->kind == SymbolKind::Function) {
                    site.callee = cs; site.indirect = false;
                    if (fi) {
                        if (std::find(fi->direct_callees.begin(), fi->direct_callees.end(), cs) == fi->direct_callees.end())
                            fi->direct_callees.push_back(cs);
                    }
                    ++model_->stats.direct_calls; ++model_->stats.direct_calls_resolved;
                } else if (cs && cs->kind == SymbolKind::Variable) {
                    site.indirect = true; record_ref(cs, fi, false, callee);   // fn-pointer var read
                    ++model_->stats.indirect_sites;
                } else {
                    // A plain `name(...)` that did not resolve to a function symbol. Still treated
                    // as indirect downstream (the target is unknown, so candidate resolution and
                    // stubbing behave the same), but counted separately: this is a gap in OUR
                    // analysis, not evidence that the code uses function pointers.
                    site.indirect = true;
                    site.unresolved = true;
                    ++model_->stats.unresolved_sites;
                }
            } else {
                site.indirect = true;                 // called through a member / expression
                walk_expr(callee, fi, false);
                ++model_->stats.indirect_sites;
            }
            for (const Expr* arg : e->list) walk_expr(arg, fi, false);
            ++model_->stats.call_sites;
            if (fi) fi->call_sites.push_back(std::move(site));
            return;
        }
        case ExprKind::Assign:
            walk_expr(e->a, fi, /*write=*/true);   // LHS is written
            walk_expr(e->b, fi, false);
            return;
        case ExprKind::Unary: {
            const bool w = (e->text == "++" || e->text == "--");
            walk_expr(e->a, fi, w);
            return;
        }
        case ExprKind::Member:
        case ExprKind::Subscript:
            walk_expr(e->a, fi, write_ctx);   // writing g.f or a[i] writes the base object
            if (e->kind == ExprKind::Subscript) walk_expr(e->b, fi, false);
            return;
        case ExprKind::Binary:
        case ExprKind::Comma:
            walk_expr(e->a, fi, false); walk_expr(e->b, fi, false);
            return;
        case ExprKind::Conditional:
            walk_expr(e->a, fi, false); walk_expr(e->b, fi, false); walk_expr(e->c, fi, false);
            return;
        case ExprKind::Paren:
            walk_expr(e->a, fi, write_ctx);
            return;
        case ExprKind::Cast:
        case ExprKind::CompoundLiteral:
        case ExprKind::SizeofExpr:
            walk_expr(e->a, fi, false);
            return;
        case ExprKind::InitList:
            for (const Expr* el : e->list) walk_expr(el, fi, false);
            return;
        default:
            return;
    }
}

void ProgramAnalyzer::walk_stmt(const Stmt* s, FunctionInfo* fi) {
    if (!s) return;
    switch (s->kind) {
        case StmtKind::Compound: for (const Stmt* it : s->body) walk_stmt(it, fi); return;
        case StmtKind::Expr:     walk_expr(s->expr, fi, false); return;
        case StmtKind::If:       walk_expr(s->expr, fi, false); walk_stmt(s->then_s, fi); walk_stmt(s->else_s, fi); return;
        case StmtKind::While:
        case StmtKind::DoWhile:
        case StmtKind::Switch:   walk_expr(s->expr, fi, false); walk_stmt(s->then_s, fi); return;
        case StmtKind::For:      walk_stmt(s->init, fi); walk_expr(s->e2, fi, false); walk_expr(s->e3, fi, false); walk_stmt(s->then_s, fi); return;
        case StmtKind::Case:     walk_expr(s->expr, fi, false); walk_stmt(s->then_s, fi); return;
        case StmtKind::Default:
        case StmtKind::Label:    walk_stmt(s->then_s, fi); return;
        case StmtKind::Return:   walk_expr(s->expr, fi, false); return;
        case StmtKind::Decl:
            if (s->decl) for (const Decl* c : s->decl->children) if (c->init) walk_expr(c->init, fi, false);
            return;
        default: return;
    }
}

void ProgramAnalyzer::walk_function(FunctionInfo& fi) {
    if (!fi.decl || !fi.decl->body) return;
    build_cfg(fi.decl->body, fi.cfg);
    fi.has_cfg = true;
    ++model_->stats.cfgs_built;
    model_->stats.cfg_blocks += fi.cfg.block_count();
    model_->stats.cfg_edges  += fi.cfg.edge_count();
    walk_stmt(fi.decl->body, &fi);
}

void ProgramAnalyzer::build_cfg(const Stmt* body, Cfg& cfg) {
    CfgBuilder b(cfg);
    b.build(body);
    b.finish();
}

//------------------------------------------------------------------------------
void ProgramAnalyzer::resolve_indirect_candidates(ProgramModel& model) {
    for (auto& fi : model.functions) {
        for (auto& site : fi.call_sites) {
            if (!site.indirect) continue;
            const std::size_t argc = site.call ? site.call->list.size() : 0;
            for (Symbol* cand : address_taken_) {
                // Signature filter: match parameter count (variadic or unknown accepted).
                std::size_t params = 0; bool variadic = false, known = false;
                if (cand->type && cand->type->kind == TypeKind::Function) {
                    params = cand->type->params.size(); variadic = cand->type->variadic; known = true;
                }
                if (!known || variadic || params == argc) site.candidates.push_back(cand);
            }
            if (!site.candidates.empty()) ++model.stats.indirect_with_candidates;
        }
    }
    model.stats.address_taken_functions = address_taken_.size();
}

void ProgramAnalyzer::compute_reachability(ProgramModel& model) {
    using cdi::frontend::StorageBits;
    std::vector<std::size_t> work;
    std::unordered_set<const Symbol*> seen;
    // Roots: defined functions with external linkage (no 'static'); they are the TU's entry
    // surface for a unit-test harness.
    for (std::size_t i = 0; i < model.functions.size(); ++i) {
        FunctionInfo& f = model.functions[i];
        if (!f.defined) continue;
        const bool is_static = f.decl && (f.decl->storage & StorageBits::SC_static);
        if (!is_static) { model.reachable_roots.push_back(i); work.push_back(i); seen.insert(f.sym); }
    }

    // A function whose ADDRESS is taken is live even if nothing calls it by name: the address
    // escapes, and whoever holds it may call it. It is reachable, but it is NOT a root - roots are
    // the TU's externally-callable entry surface, and a static callback is not that. Keeping the
    // two distinct is why this seeds `work` rather than `reachable_roots`.
    //
    // Without this, FreeRTOS `timers.c` lost 4 of its 28 functions: `prvTimerTask` is static and
    // only ever handed to xTaskCreateStatic as `&prvTimerTask`, so it looked dead - and it is the
    // sole caller of prvGetNextExpireTime, prvProcessTimerOrBlockTask and
    // prvProcessReceivedCommands, which then looked dead too.
    //
    // The failure mode is silence: nothing errors, those functions just never get tests.
    for (std::size_t i = 0; i < model.functions.size(); ++i) {
        FunctionInfo& f = model.functions[i];
        if (!f.defined || !f.address_taken) continue;
        if (seen.insert(f.sym).second) work.push_back(i);
    }
    while (!work.empty()) {
        FunctionInfo& f = model.functions[work.back()]; work.pop_back();
        for (Symbol* callee : f.direct_callees) {
            if (seen.insert(callee).second)
                if (FunctionInfo* cf = fn_of(callee)) work.push_back(fn_index_[callee]);
        }
    }
    model.stats.reachable_functions = seen.size();
}

void ProgramAnalyzer::classify_externals(ProgramModel& model) {
    std::unordered_map<std::string, std::size_t> ext_index;
    auto add_ext = [&](std::string_view name, Symbol* sym, External::Kind kind) {
        auto it = ext_index.find(std::string(name));
        if (it != ext_index.end()) { ++model.externals[it->second].ref_count; return; }
        // M6.5: a Toolchain external (memcpy, compiler intrinsics, ...) is linked against its real
        // implementation, not treated as a user dependency needing a stub. Attribute once; drop it.
        const DeclarationOrigin org = origin_of(sym);
        if (org.is_toolchain()) return;
        External e; e.name = name; e.sym = sym; e.kind = kind;
        e.origin = classify_origin(name); e.decl_origin = org; e.ref_count = 1;
        ext_index[std::string(name)] = model.externals.size();
        model.externals.push_back(e);
    };
    for (auto& fi : model.functions) {
        for (auto& site : fi.call_sites) {
            if (site.callee && !site.callee->defined)
                add_ext(site.callee->name, site.callee, External::Kind::Function);
            else if (!site.callee && site.call && site.call->a &&
                     site.call->a->kind == ExprKind::Ident) {
                Symbol* s = sema_.ref_of(site.call->a);
                if (!s) add_ext(site.call->a->text, nullptr, External::Kind::Function);  // unresolved call
            }
        }
    }
    for (auto& gi : model.globals) {
        if (!gi.defined) add_ext(gi.sym->name, gi.sym, External::Kind::Variable);
    }
    model.stats.externals = model.externals.size();
    for (const auto& e : model.externals) {
        switch (e.origin) {
            case External::Origin::StdLib:    ++model.stats.ext_stdlib; break;
            case External::Origin::Toolchain: ++model.stats.ext_toolchain; break;
            case External::Origin::Project:   ++model.stats.ext_project; break;
            default:                          ++model.stats.ext_unknown; break;
        }
    }
}

//------------------------------------------------------------------------------
DeclarationOrigin ProgramAnalyzer::origin_of(const Symbol* sym) const {
    return attr_ ? attr_->attribute(sym) : DeclarationOrigin{};
}

void ProgramAnalyzer::analyze(Decl* tu, ProgramModel& model, const IOriginAttributor* attr) {
    model_ = &model;
    attr_ = attr;
    if (!tu) return;
    index_symbols(model);
    // Global initialisers first: function-pointer tables (`Handler tbl[] = { f1, f2 }`) take
    // the address of their targets there, and those are the candidates for indirect calls.
    for (auto& gi : model.globals)
        if (gi.sym->decl && gi.sym->decl->init) walk_expr(gi.sym->decl->init, nullptr, false);
    for (auto& fi : model.functions) if (fi.defined) walk_function(fi);
    resolve_indirect_candidates(model);
    compute_reachability(model);
    classify_externals(model);
}

}  // namespace cdi::analysis
