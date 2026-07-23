// analysis/program_model.h - the program-analysis result for one translation unit (M6).
//
// PURPOSE
//   Build graphs ON TOP of the semantic model, not more name resolution. Answers the
//   questions stub/test generation will ask: who calls whom, what does each function read and
//   write, which calls are indirect and what could they target, what is reachable, and which
//   dependencies are EXTERNAL (declared here, defined elsewhere -> must be stubbed).
//
// DEPENDENCIES  Core, Frontend (AST), Semantic (Symbol/Scope/SemanticModel). No profile logic
//   of its own; compiler-specifics already entered as generic AST/semantic data.
//
// THREAD SAFETY  One ProgramModel per TU, built single-threaded, then read-only.

#pragma once

#include "analysis/declaration_origin.h"
#include "frontend/ast.h"
#include "semantic/semantic_model.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace cdi::analysis {

using cdi::frontend::Decl;
using cdi::frontend::Stmt;
using cdi::frontend::Expr;
using cdi::semantic::Symbol;

// ---------------------------------------------------------------------------
// Control-flow graph (per function).
// ---------------------------------------------------------------------------
struct BasicBlock {
    std::uint32_t          id = 0;
    std::vector<Stmt*>     stmts;      // straight-line statements in this block
    std::vector<std::uint32_t> succ;   // successor block ids
    bool                   is_exit = false;
};

struct Cfg {
    std::vector<BasicBlock> blocks;
    std::uint32_t           entry = 0;
    [[nodiscard]] std::size_t block_count() const noexcept { return blocks.size(); }
    [[nodiscard]] std::size_t edge_count() const noexcept {
        std::size_t e = 0; for (const auto& b : blocks) e += b.succ.size(); return e;
    }
};

// ---------------------------------------------------------------------------
// A call site and its resolution.
// ---------------------------------------------------------------------------
struct CallSite {
    const Expr* call    = nullptr;   // the Call expression
    Symbol*     callee  = nullptr;   // resolved direct target (null if indirect/unresolved)
    bool        indirect = false;    // called through a pointer / member / expression
    // UNRESOLVED is not the same thing as INDIRECT, though both leave `callee` null.
    //
    // Indirect  = the code genuinely calls through a pointer; the target is a runtime property.
    // Unresolved = a plain `name(...)` we could not tie to a function symbol. That is a statement
    //              about OUR analysis, not about the code - and it usually means the include path
    //              is wrong, which is the single most valuable thing to be able to report.
    //
    // Collapsing them (both were counted as "indirect calls") hid exactly that diagnostic behind
    // a number users would read as "this code uses callbacks".
    bool        unresolved = false;
    std::vector<Symbol*> candidates; // for indirect sites: possible targets (address-taken fns)
};

// ---------------------------------------------------------------------------
// Per-function analysis.
// ---------------------------------------------------------------------------
struct FunctionInfo {
    Symbol*              sym = nullptr;
    Decl*                decl = nullptr;
    bool                 defined = false;
    bool                 address_taken = false;   // used as a value -> indirect-call candidate

    std::vector<Symbol*> direct_callees;          // resolved outgoing direct calls (unique)
    std::vector<CallSite> call_sites;             // every call site (direct + indirect)
    std::vector<Symbol*> reads_globals;           // file-scope vars read
    std::vector<Symbol*> writes_globals;          // file-scope vars written

    Cfg                  cfg;
    bool                 has_cfg = false;
};

struct GlobalInfo {
    Symbol*              sym = nullptr;
    bool                 defined = false;         // has an initializer / tentative def here
    DeclarationOrigin    decl_origin;             // M6.5: file-attributed origin
    // A block-scope `static` is global STATE with local VISIBILITY. It has the same lifetime as a
    // file-scope variable and carries values between calls, so a test must be able to set and reset
    // it - but it cannot be named from outside its function, which changes how a harness reaches it.
    //
    // Tracking only file-scope variables made functions with hidden state look pure:
    // `prvSampleTimeNow` reads and writes `xLastTime` and was reported as having no global access at
    // all, so its oracle claimed determinism that does not hold - a golden baseline recorded on the
    // first call fails on the second.
    bool                 function_scope = false;  // declared `static` inside a function body
    Symbol*              owner_function = nullptr;// which function, when function_scope
    std::vector<Symbol*> readers;
    std::vector<Symbol*> writers;
};

// An external dependency: referenced here, but its definition lives elsewhere.
struct External {
    enum class Kind : std::uint8_t { Function, Variable };
    enum class Origin : std::uint8_t { Unknown, StdLib, Toolchain, Project };
    Symbol*          sym = nullptr;
    std::string_view name;
    Kind             kind = Kind::Function;
    Origin           origin = Origin::Unknown;
    DeclarationOrigin decl_origin;   // M6.5: file-attributed origin (replaces the name heuristic)
    std::size_t      ref_count = 0;
};

struct AnalysisStats {
    std::size_t functions_defined = 0, functions_declared = 0;
    std::size_t call_sites = 0, direct_calls = 0, direct_calls_resolved = 0;
    std::size_t indirect_sites = 0, indirect_with_candidates = 0;
    std::size_t unresolved_sites = 0;   // plain-name calls we could not resolve; see CallSite
    std::size_t globals = 0, global_refs = 0, global_reads = 0, global_writes = 0;
    std::size_t cfgs_built = 0, cfg_blocks = 0, cfg_edges = 0;
    std::size_t externals = 0, address_taken_functions = 0;
    std::size_t reachable_functions = 0;
    std::size_t ext_stdlib = 0, ext_toolchain = 0, ext_project = 0, ext_unknown = 0;
};

class ProgramModel {
public:
    std::vector<FunctionInfo> functions;
    std::vector<GlobalInfo>   globals;
    std::vector<External>     externals;
    std::vector<std::size_t>  reachable_roots;   // indices of root functions (defined, exported)
    AnalysisStats             stats;

    [[nodiscard]] FunctionInfo* find_function(const Symbol* s) {
        for (auto& f : functions) if (f.sym == s) return &f;
        return nullptr;
    }
};

}  // namespace cdi::analysis
