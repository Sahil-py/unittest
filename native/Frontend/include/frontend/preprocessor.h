// frontend/preprocessor.h - C17 preprocessing (translation phase 4).
//
// PURPOSE
//   Turn a main source file into a single expanded pp-token stream: resolve #include, expand
//   macros (#define / # / ##), evaluate #if/#ifdef/#elif conditionals, honour #pragma once
//   and include guards, and seed the compiler's predefined macros.
//
// COMPILER-INDEPENDENCE (the load-bearing design point)
//   The preprocessor contains NO TASKING knowledge. It gets predefined macros and pragma
//   awareness from the CompilerProfile. That is exactly why the SAS_ECU corpus works: iLLD
//   selects its per-compiler headers with `#if defined(__TASKING__) ...`, and seeding that
//   macro (from the profile) makes the preprocessor take the TASKING branch structurally.
//
// DEPENDENCIES  Core (SourceSpan, Arena, DiagnosticSink), Profile (CompilerProfile),
//   frontend/{token,lexer,source_manager,macro}.
//
// THREAD SAFETY  Single-threaded phase. One Preprocessor per translation unit.

#pragma once

#include "core/arena.h"
#include "core/diagnostic.h"
#include "frontend/lexer.h"
#include "frontend/line_marker.h"
#include "frontend/macro.h"
#include "frontend/source_manager.h"
#include "frontend/token.h"
#include "profile/compiler_profile.h"

#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

namespace cdi::frontend {

struct PreprocStats {
    std::size_t includes_resolved   = 0;
    std::size_t includes_unresolved = 0;
    std::size_t macro_expansions    = 0;
    std::size_t tokens_out          = 0;
    std::size_t max_include_depth    = 0;
    std::vector<std::string> unresolved_headers;   // for the progress report (deduped-ish)
};

class Preprocessor {
public:
    Preprocessor(SourceManager& sm, const profile::CompilerProfile* profile,
                 core::DiagnosticSink& diags);

    // --- Include search configuration (KB include_search.md order). ---
    void add_quote_dir(std::string dir);    // searched for "..." (after current-file dir)
    void add_system_dir(std::string dir);   // -I / <...> search

    // --- Macro configuration. ---
    void seed_predefined();                                  // profile macros + __FILE__ etc.
    void define_object(std::string_view name, std::string_view value);   // -D name=value
    void undefine(std::string_view name);

    // --- Drive it. ---
    [[nodiscard]] bool set_main_file(core::FileId file);
    [[nodiscard]] Token next();                       // next expanded token (EOF at end)
    [[nodiscard]] std::vector<Token> run();           // convenience: all tokens incl. EOF

    [[nodiscard]] const PreprocStats& stats() const noexcept { return stats_; }
    [[nodiscard]] MacroTable& macros() noexcept { return macros_; }

    // Compiler linemarkers recognised while preprocessing a .i (ADR-017 M3). Empty for raw source
    // that carries none. RECOGNITION + PRESERVATION only - a future SourceMapper consumes these;
    // the preprocessor itself does no mapping.
    [[nodiscard]] const std::vector<LineMarker>& line_markers() const noexcept {
        return line_markers_;
    }

private:
    // A file being read (an entry in the #include stack).
    struct Frame {
        core::FileId file;
        std::unique_ptr<Lexer> lexer;
    };

    // Conditional-group state (#if/#elif/#else nesting).
    struct Cond {
        bool active;        // this branch currently emits tokens
        bool parent_active; // the enclosing group was active
        bool any_taken;     // some branch in this group has been taken
        bool seen_else;
    };

    // --- token plumbing ---
    Token lex_raw();                     // next token from the include stack (NewLine/Comment kept)
    Token pp_token();                    // after directives+conditionals; pre-expansion
    void  push_back(Token t);            // return a token to the stream
    void  push_tokens(const std::vector<Token>& toks);   // in order (front consumed first)
    [[nodiscard]] bool conditionals_active() const;

    // --- directives ---
    void handle_directive();
    // Record a recognised linemarker (ADR-017 M3). Neutral: any textual form (GNU `# L "F" flags`,
    // ISO `#line L "F"`) funnels here. Best-effort - a malformed marker is skipped, never fatal.
    void capture_line_marker(const Token& first, const std::vector<Token>& rest, bool gnu_form);
    void directive_include(std::vector<Token>& line);
    void directive_define(std::vector<Token>& line);
    void directive_undef(std::vector<Token>& line);
    void directive_if(bool value);
    void directive_ifdef(std::vector<Token>& line, bool want_defined);
    void directive_elif(std::vector<Token>& line);
    void directive_else();
    void directive_endif();
    std::vector<Token> read_directive_line();   // tokens after the name, to end-of-line

    // --- macro expansion ---
    [[nodiscard]] bool try_expand(const Token& name);       // pushes expansion; false if not a macro
    std::vector<Token> expand_object(const MacroDef& m, const Token& invoker);
    bool collect_args(std::vector<std::vector<Token>>& args, const MacroDef& m);
    std::vector<Token> substitute(const MacroDef& m, std::vector<std::vector<Token>>& args,
                                  const Token& invoker);
    std::vector<Token> fully_expand(std::vector<Token> toks);

    // --- #if constant expression ---
    [[nodiscard]] bool eval_condition(std::vector<Token> line);

    // --- helpers ---
    bool resolve_include(std::string_view name, bool angled, std::string& out_path);
    Token synth(TokenKind kind, std::string text, core::SourceSpan span);
    static bool is_directive_intro(const Token& t);

    SourceManager&                    sm_;
    const profile::CompilerProfile*   profile_;
    core::DiagnosticSink&             diags_;
    core::Arena                       arena_;
    MacroTable                        macros_;

    std::vector<Frame>                includes_;
    std::vector<Token>                stack_;        // pushback/expansion; back() consumed next
    std::vector<Cond>                 cond_;
    std::vector<std::string>          quote_dirs_;
    std::vector<std::string>          system_dirs_;
    std::unordered_set<std::string>   pragma_once_;  // canonical paths seen with #pragma once
    PreprocStats                      stats_;
    std::vector<LineMarker>           line_markers_;  // ADR-017 M3: recognised, not yet mapped
    int                               expand_guard_ = 0;   // runaway-expansion safety net
};

}  // namespace cdi::frontend
