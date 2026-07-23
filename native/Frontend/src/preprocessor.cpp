#include "frontend/preprocessor.h"

#include "core/utf8.h"

#include <cstring>
#include <filesystem>

namespace cdi::frontend {

namespace {
constexpr core::DiagCode kPpError{"CDI-PP-0001"};
constexpr core::DiagCode kPpWarn {"CDI-PP-0002"};

bool is_trivia(const Token& t) {
    return t.kind == TokenKind::Comment || t.kind == TokenKind::NewLine;
}
}  // namespace

Preprocessor::Preprocessor(SourceManager& sm, const profile::CompilerProfile* profile,
                           core::DiagnosticSink& diags)
    : sm_(sm), profile_(profile), diags_(diags) {}

void Preprocessor::add_quote_dir(std::string dir)  { quote_dirs_.push_back(std::move(dir)); }
void Preprocessor::add_system_dir(std::string dir) { system_dirs_.push_back(std::move(dir)); }

//------------------------------------------------------------------------------
Token Preprocessor::synth(TokenKind kind, std::string text, core::SourceSpan span) {
    std::span<char> buf = arena_.allocate_array<char>(text.size());
    if (!text.empty()) std::memcpy(buf.data(), text.data(), text.size());
    Token t;
    t.kind  = kind;
    t.text  = std::string_view(buf.data(), buf.size());
    t.span  = span;
    t.flags = TokenFlags::FromMacro;
    return t;
}

void Preprocessor::define_object(std::string_view name, std::string_view value) {
    MacroDef m;
    m.name = macros_.intern(std::string(name));
    m.predefined = true;
    if (!value.empty()) {
        // Lex the value string into body tokens (owned via intern).
        std::string_view held = macros_.intern(std::string(value));
        Lexer lx(core::FileId::Invalid, held, nullptr);
        for (Token t = lx.next(); !t.is_eof(); t = lx.next()) {
            if (!is_trivia(t)) m.body.push_back(t);
        }
    }
    macros_.define(std::move(m));
}

void Preprocessor::undefine(std::string_view name) { macros_.undef(name); }

void Preprocessor::seed_predefined() {
    if (profile_) {
        for (const auto& md : profile_->predefined_macros()) {
            define_object(md.name, md.value);
        }
    }
    // Builtins the preprocessor itself owns. __FILE__/__LINE__ are handled dynamically in
    // try_expand; __DATE__/__TIME__ are fixed (determinism invariant D1 - never real time).
    define_object("__DATE__", "\"Jan  1 2020\"");
    define_object("__TIME__", "\"00:00:00\"");
}

//------------------------------------------------------------------------------
bool Preprocessor::set_main_file(core::FileId file) {
    if (!sm_.has(file)) return false;
    Frame f;
    f.file  = file;
    f.lexer = std::make_unique<Lexer>(file, sm_.text_of(file), &diags_);
    includes_.push_back(std::move(f));
    return true;
}

void Preprocessor::push_back(Token t) { stack_.push_back(t); }

void Preprocessor::push_tokens(const std::vector<Token>& toks) {
    // Push in reverse so toks.front() is consumed first (back() of stack_ is next).
    for (auto it = toks.rbegin(); it != toks.rend(); ++it) stack_.push_back(*it);
}

Token Preprocessor::lex_raw() {
    if (!stack_.empty()) {
        Token t = stack_.back();
        stack_.pop_back();
        return t;
    }
    while (!includes_.empty()) {
        Token t = includes_.back().lexer->next();
        if (t.is_eof()) { includes_.pop_back(); continue; }
        return t;
    }
    Token eof;
    eof.kind = TokenKind::EndOfFile;
    return eof;
}

bool Preprocessor::conditionals_active() const {
    for (const Cond& c : cond_) if (!c.active) return false;
    return true;
}

bool Preprocessor::is_directive_intro(const Token& t) {
    return t.is_punct("#") && t.starts_line() && !has_flag(t.flags, TokenFlags::FromMacro);
}

//------------------------------------------------------------------------------
Token Preprocessor::pp_token() {
    for (;;) {
        Token t = lex_raw();
        if (t.is_eof()) return t;
        if (is_trivia(t)) continue;
        // A '#' is a directive introducer only at the physical file level (stack empty),
        // never from macro expansion or pushback.
        if (stack_.empty() && is_directive_intro(t)) { handle_directive(); continue; }
        if (!conditionals_active()) continue;   // inside a false #if branch: drop token
        return t;
    }
}

//------------------------------------------------------------------------------
std::vector<Token> Preprocessor::read_directive_line() {
    std::vector<Token> line;
    for (;;) {
        Token t = lex_raw();
        if (t.is_eof()) break;
        if (t.kind == TokenKind::NewLine) break;
        if (t.kind == TokenKind::Comment) continue;
        line.push_back(t);
    }
    return line;
}

void Preprocessor::handle_directive() {
    // Read the directive keyword. (The '#' was already consumed by pp_token.)
    Token d;
    do { d = lex_raw(); } while (d.kind == TokenKind::Comment);
    if (d.kind == TokenKind::NewLine || d.is_eof()) return;   // null directive: `#`
    if (d.kind != TokenKind::Identifier) {                    // e.g. GNU line marker `# 12 "f"`
        std::vector<Token> rest = read_directive_line();
        capture_line_marker(d, rest, /*gnu_form=*/true);       // ADR-017 M3: preserve, still discard
        return;
    }
    const std::string_view name = d.text;
    const bool active = conditionals_active();

    // ---- Conditional directives: ALWAYS processed (to keep nesting balanced). ----
    if (name == "if") {
        auto line = read_directive_line();
        const bool v = active && eval_condition(std::move(line));
        cond_.push_back(Cond{v, active, v, false});
        return;
    }
    if (name == "ifdef" || name == "ifndef") {
        auto line = read_directive_line();
        const bool want = (name == "ifdef");
        bool def = false;
        if (!line.empty() && line[0].kind == TokenKind::Identifier)
            def = macros_.defined(line[0].text);
        const bool v = active && (def == want);
        cond_.push_back(Cond{v, active, v, false});
        return;
    }
    if (name == "elif") {
        auto line = read_directive_line();
        if (cond_.empty()) { diags_.raise(core::Severity::Error, core::Category::Preprocess,
                                          kPpError, "#elif without #if", d.span); return; }
        Cond& c = cond_.back();
        if (c.seen_else) { diags_.raise(core::Severity::Error, core::Category::Preprocess,
                                        kPpError, "#elif after #else", d.span); return; }
        if (!c.parent_active || c.any_taken) { c.active = false; }
        else { const bool v = eval_condition(std::move(line)); c.active = v; c.any_taken = v; }
        return;
    }
    if (name == "else") {
        (void)read_directive_line();
        if (cond_.empty()) { diags_.raise(core::Severity::Error, core::Category::Preprocess,
                                          kPpError, "#else without #if", d.span); return; }
        Cond& c = cond_.back();
        c.seen_else = true;
        c.active = c.parent_active && !c.any_taken;
        if (c.active) c.any_taken = true;
        return;
    }
    if (name == "endif") {
        (void)read_directive_line();
        if (!cond_.empty()) cond_.pop_back();
        return;
    }

    // ---- Everything else is skipped inside a false branch. ----
    if (!active) { (void)read_directive_line(); return; }

    if (name == "include" || name == "include_next") {
        // Lex the header name straight from the current file's lexer (it must NOT be
        // tokenised as `<` ident `.` ident `>`). This works because a directive is only
        // recognised at the physical level, so the top frame's lexer is positioned here.
        Lexer& lx = *includes_.back().lexer;
        Token hn;
        if (lx.lex_header_name(hn)) {
            (void)read_directive_line();          // consume up to newline
            std::vector<Token> one{hn};
            directive_include(one);
        } else {
            auto line = read_directive_line();
            auto expanded = fully_expand(std::move(line));
            directive_include(expanded);
        }
        return;
    }
    if (name == "define") { auto line = read_directive_line(); directive_define(line);  return; }
    if (name == "undef")  { auto line = read_directive_line(); directive_undef(line);   return; }
    if (name == "error") {
        auto line = read_directive_line();
        diags_.raise(core::Severity::Error, core::Category::Preprocess, kPpError,
                     "#error directive", d.span);
        return;
    }
    if (name == "warning" || name == "pragma" || name == "line" ||
        name == "ident" || name == "sccs" || name == "assert" || name == "unassert") {
        // Recognised, not acted upon here. #pragma once is handled below.
        auto line = read_directive_line();
        if (name == "line") capture_line_marker(d, line, /*gnu_form=*/false);  // ADR-017 M3
        if (name == "pragma" && !line.empty() && line[0].kind == TokenKind::Identifier &&
            line[0].text == "once") {
            pragma_once_.insert(std::string(sm_.path_of(includes_.back().file)));
        }
        return;
    }
    // Unknown directive: ignore its line (do not fail the whole TU).
    (void)read_directive_line();
}

//------------------------------------------------------------------------------
// ADR-017 M3: capture a recognised linemarker. Best-effort - a malformed marker is skipped, never
// fatal, and never alters the token stream (the caller has already consumed the directive line).
namespace {
std::uint32_t marker_uint(std::string_view s) {
    std::uint32_t v = 0;
    for (char c : s) { if (c < '0' || c > '9') break; v = v * 10u + std::uint32_t(c - '0'); }
    return v;
}
std::string_view marker_unquote(const Token& t) {
    if (t.kind != TokenKind::StringLiteral || t.text.size() < 2) return {};
    // Strip the surrounding quotes; ignore any encoding prefix (linemarker files have none).
    std::string_view s = t.text;
    const std::size_t open = s.find('"');
    if (open == std::string_view::npos || s.back() != '"') return {};
    return s.substr(open + 1, s.size() - open - 2);
}
}  // namespace

void Preprocessor::capture_line_marker(const Token& first, const std::vector<Token>& rest,
                                       bool gnu_form) {
    LineMarker m;
    m.physical_offset = first.span.byte_start;   // M4 gives byte offsets, not line numbers

    if (gnu_form) {
        // `# <presumed_line> "<file>" <flags...>`  (first == the number token)
        m.presumed_line = marker_uint(first.text);
        if (!rest.empty()) m.file = marker_unquote(rest.front());
        for (std::size_t i = 1; i < rest.size(); ++i) {
            if (rest[i].kind != TokenKind::PpNumber) continue;
            switch (marker_uint(rest[i].text)) {
                case 1: m.flags |= LM_NewFile;    break;
                case 2: m.flags |= LM_ReturnFile; break;
                case 3: m.flags |= LM_System;     break;
                case 4: m.flags |= LM_ExternC;    break;
                default: break;
            }
        }
    } else {
        // ISO `#line <presumed_line> ["<file>"]`  (first == the `line` identifier; rest is the args)
        if (rest.empty() || rest[0].kind != TokenKind::PpNumber) return;   // malformed -> skip
        m.presumed_line = marker_uint(rest[0].text);
        if (rest.size() >= 2) m.file = marker_unquote(rest[1]);
    }

    line_markers_.push_back(m);
}

//------------------------------------------------------------------------------
bool Preprocessor::resolve_include(std::string_view name, bool angled, std::string& out) {
    namespace fs = std::filesystem;
    std::error_code ec;

    auto try_dir = [&](const std::string& dir) -> bool {
        fs::path p = fs::path(dir) / std::string(name);
        if (fs::exists(p, ec) && fs::is_regular_file(p, ec)) { out = p.string(); return true; }
        return false;
    };

    // Absolute path: use as-is.
    fs::path np{std::string(name)};
    if (np.is_absolute()) {
        if (fs::exists(np, ec)) { out = np.string(); return true; }
        return false;
    }

    // Quoted: current file's directory first, then quote dirs.
    if (!angled) {
        const std::string cur(sm_.path_of(includes_.back().file));
        fs::path curdir = fs::path(cur).parent_path();
        if (try_dir(curdir.string())) return true;
        for (const auto& d : quote_dirs_) if (try_dir(d)) return true;
    }
    // Both forms then search the system/-I dirs.
    for (const auto& d : system_dirs_) if (try_dir(d)) return true;
    return false;
}

void Preprocessor::directive_include(std::vector<Token>& line) {
    if (line.empty()) return;

    bool angled = false;
    std::string name;

    if (line[0].kind == TokenKind::HeaderName) {
        std::string_view s = line[0].text;
        angled = !s.empty() && s.front() == '<';
        if (s.size() >= 2) name = std::string(s.substr(1, s.size() - 2));
    } else if (line[0].kind == TokenKind::StringLiteral) {
        std::string_view s = line[0].text;
        if (s.size() >= 2) name = std::string(s.substr(1, s.size() - 2));
        angled = false;
    } else if (line[0].is_punct("<")) {
        angled = true;
        for (std::size_t i = 1; i < line.size() && !line[i].is_punct(">"); ++i)
            name += std::string(line[i].text);
    } else {
        return;   // unrecognised include operand
    }

    std::string path;
    if (!resolve_include(name, angled, path)) {
        ++stats_.includes_unresolved;
        if (stats_.unresolved_headers.size() < 200) stats_.unresolved_headers.push_back(name);
        return;   // continue preprocessing (do NOT abort the TU on a missing header)
    }

    // #pragma once / re-include guard by canonical path.
    std::error_code ec;
    std::string canon = std::filesystem::weakly_canonical(path, ec).string();
    if (ec) canon = path;
    if (pragma_once_.count(canon)) { ++stats_.includes_resolved; return; }

    auto id = sm_.load_file(path);
    if (!id) { ++stats_.includes_unresolved; return; }

    ++stats_.includes_resolved;
    Frame f;
    f.file  = id.value();
    f.lexer = std::make_unique<Lexer>(id.value(), sm_.text_of(id.value()), &diags_);
    includes_.push_back(std::move(f));
    stats_.max_include_depth = std::max(stats_.max_include_depth, includes_.size());
}

void Preprocessor::directive_define(std::vector<Token>& line) {
    if (line.empty() || line[0].kind != TokenKind::Identifier) return;
    MacroDef m;
    m.name = line[0].text;
    m.span = line[0].span;

    std::size_t i = 1;
    // Function-like iff '(' immediately follows the name with NO intervening whitespace.
    if (i < line.size() && line[i].is_punct("(") && !has_flag(line[i].flags, TokenFlags::LeadingSpace)) {
        m.function_like = true;
        ++i;   // past '('
        bool expect_param = true;
        while (i < line.size() && !line[i].is_punct(")")) {
            const Token& t = line[i];
            if (t.is_punct("...")) { m.variadic = true; ++i; break; }
            if (t.is_punct(",")) { expect_param = true; ++i; continue; }
            if (t.kind == TokenKind::Identifier && expect_param) {
                m.params.push_back(t.text); expect_param = false; ++i; continue;
            }
            ++i;   // tolerate anything odd
        }
        while (i < line.size() && !line[i].is_punct(")")) ++i;
        if (i < line.size()) ++i;   // past ')'
    }
    for (; i < line.size(); ++i) m.body.push_back(line[i]);
    macros_.define(std::move(m));
}

void Preprocessor::directive_undef(std::vector<Token>& line) {
    if (!line.empty() && line[0].kind == TokenKind::Identifier) macros_.undef(line[0].text);
}

//------------------------------------------------------------------------------
// Macro expansion (streaming). Object/function-like, #, ##, blue-paint recursion guard.
//------------------------------------------------------------------------------
bool Preprocessor::try_expand(const Token& name) {
    // Dynamic builtins.
    if (name.text == "__LINE__") {
        auto lc = sm_.line_col(name.span.file, name.span.byte_start);
        push_back(synth(TokenKind::PpNumber, std::to_string(lc.line), name.span));
        return true;
    }
    if (name.text == "__FILE__") {
        std::string q = "\"" + std::string(sm_.path_of(name.span.file)) + "\"";
        push_back(synth(TokenKind::StringLiteral, q, name.span));
        return true;
    }

    const MacroDef* m = macros_.find(name.text);
    if (!m) return false;

    if (!m->function_like) {
        std::vector<Token> repl = expand_object(*m, name);
        push_tokens(repl);
        ++stats_.macro_expansions;
        return true;
    }

    // Function-like: needs a '(' next (skip comments, NOT newlines - keep it simple/robust).
    Token la;
    do { la = lex_raw(); } while (la.kind == TokenKind::Comment);
    if (!la.is_punct("(")) { push_back(la); return false; }   // not an invocation

    std::vector<std::vector<Token>> args;
    if (!collect_args(args, *m)) return true;   // error already reported; swallow name
    std::vector<Token> repl = substitute(*m, args, name);
    push_tokens(repl);
    ++stats_.macro_expansions;
    return true;
}

std::vector<Token> Preprocessor::expand_object(const MacroDef& m, const Token& invoker) {
    std::vector<std::vector<Token>> none;
    return substitute(m, none, invoker);
}

// Read args after the already-consumed '('. Splits on top-level commas; nested parens keep
// commas. Fills `args` (one token list per parameter, plus a trailing list for variadic).
bool Preprocessor::collect_args(std::vector<std::vector<Token>>& args, const MacroDef& m) {
    args.clear();
    std::vector<Token> cur;
    int depth = 0;
    const bool variadic = m.variadic;
    const std::size_t fixed = m.params.size();

    for (;;) {
        Token t = lex_raw();
        if (t.is_eof()) return false;   // unterminated invocation
        if (t.kind == TokenKind::NewLine || t.kind == TokenKind::Comment) {
            if (!cur.empty()) cur.back().flags |= TokenFlags::LeadingSpace;   // keep a space
            continue;
        }
        if (t.is_punct("(")) { ++depth; cur.push_back(t); continue; }
        if (t.is_punct(")")) {
            if (depth == 0) { args.push_back(std::move(cur)); break; }
            --depth; cur.push_back(t); continue;
        }
        if (t.is_punct(",") && depth == 0) {
            // A comma separates args - unless we are already in the variadic tail.
            if (variadic && args.size() >= fixed && fixed > 0) { cur.push_back(t); continue; }
            args.push_back(std::move(cur));
            cur.clear();
            continue;
        }
        cur.push_back(t);
    }
    // A single empty arg for a zero-param macro invoked as FOO() is "no args".
    if (args.size() == 1 && args[0].empty() && m.params.empty() && !variadic) args.clear();
    return true;
}

namespace {

// Stringize a token list into a single string-literal spelling (C17 6.10.3.2).
std::string stringize(const std::vector<Token>& toks) {
    std::string s = "\"";
    for (std::size_t i = 0; i < toks.size(); ++i) {
        if (i != 0 && has_flag(toks[i].flags, TokenFlags::LeadingSpace)) s += ' ';
        for (char c : toks[i].text) {
            if (c == '"' || c == '\\') s += '\\';
            s += c;
        }
    }
    s += "\"";
    return s;
}

}  // namespace

std::vector<Token> Preprocessor::substitute(const MacroDef& m,
                                            std::vector<std::vector<Token>>& args,
                                            const Token& invoker) {
    // Map param name -> arg index (variadic tail collected into __VA_ARGS__).
    auto arg_for = [&](std::string_view pname, const std::vector<Token>*& out) -> bool {
        std::size_t idx = 0;
        if (m.has_param(pname, idx)) {
            out = (idx < args.size()) ? &args[idx] : nullptr;
            return true;
        }
        if (m.variadic && pname == "__VA_ARGS__") {
            static thread_local std::vector<Token> va;   // rebuilt each call
            va.clear();
            for (std::size_t k = m.params.size(); k < args.size(); ++k) {
                if (k > m.params.size() && !va.empty()) {
                    Token comma = invoker; comma.kind = TokenKind::Punctuator;
                    comma.text = ","; comma.flags = TokenFlags::FromMacro; va.push_back(comma);
                }
                for (const Token& t : args[k]) va.push_back(t);
            }
            out = &va;
            return true;
        }
        return false;
    };

    // Pass A: substitute params and '#'; keep '##' markers.
    std::vector<Token> mid;
    const std::vector<Token>& body = m.body;
    for (std::size_t i = 0; i < body.size(); ++i) {
        const Token& t = body[i];

        if (t.is_punct("#") && m.function_like && i + 1 < body.size() &&
            body[i + 1].kind == TokenKind::Identifier) {
            const std::vector<Token>* a = nullptr;
            if (arg_for(body[i + 1].text, a)) {
                mid.push_back(synth(TokenKind::StringLiteral, stringize(a ? *a : std::vector<Token>{}),
                                    invoker.span));
                ++i;
                continue;
            }
        }
        if (t.kind == TokenKind::Identifier) {
            const std::vector<Token>* a = nullptr;
            if (arg_for(t.text, a)) {
                if (a) for (const Token& at : *a) mid.push_back(at);
                else {
                    // empty arg: leave a placemarker (empty) - represented by nothing, but
                    // for '##' we need a marker. Use an Unknown empty token.
                    Token ph = synth(TokenKind::Unknown, "", invoker.span);
                    mid.push_back(ph);
                }
                continue;
            }
        }
        mid.push_back(t);
    }

    // Pass B: process '##' pastes.
    std::vector<Token> out;
    for (std::size_t i = 0; i < mid.size(); ++i) {
        if (mid[i].is_punct("##") && !out.empty() && i + 1 < mid.size()) {
            Token lhs = out.back(); out.pop_back();
            Token rhs = mid[i + 1];
            std::string pasted = std::string(lhs.text) + std::string(rhs.text);
            // Re-lex the pasted spelling; use the first token (best effort).
            TokenKind pk = TokenKind::Identifier;
            if (!pasted.empty()) {
                Lexer lx(core::FileId::Invalid, pasted, nullptr);
                Token first = lx.next();
                pk = first.kind;
            }
            if (!pasted.empty()) out.push_back(synth(pk, pasted, invoker.span));
            ++i;   // skip rhs
            continue;
        }
        if (mid[i].kind == TokenKind::Unknown && mid[i].text.empty()) continue;  // drop placemarker
        out.push_back(mid[i]);
    }

    // Blue paint: mark this macro's own name in the result so it is not re-expanded.
    for (Token& t : out) {
        if (t.kind == TokenKind::Identifier && t.text == m.name) t.flags |= TokenFlags::NoExpand;
    }
    return out;
}

// Fully expand a standalone token list (used by #if conditions and argument pre-expansion).
std::vector<Token> Preprocessor::fully_expand(std::vector<Token> toks) {
    std::vector<Token> out;
    out.reserve(toks.size());
    std::size_t i = 0;
    int guard = 0;
    while (i < toks.size()) {
        const Token& t = toks[i];
        if (t.kind == TokenKind::Identifier && !has_flag(t.flags, TokenFlags::NoExpand) &&
            ++guard < 200000) {
            const MacroDef* m = macros_.find(t.text);
            if (m && !m->function_like) {
                std::vector<std::vector<Token>> none;
                std::vector<Token> repl = substitute(*m, none, t);
                std::vector<Token> ex = fully_expand(std::move(repl));
                for (auto& e : ex) out.push_back(e);
                ++i;
                continue;
            }
            if (m && m->function_like) {
                // find '(' ahead (skip trivia)
                std::size_t j = i + 1;
                while (j < toks.size() && is_trivia(toks[j])) ++j;
                if (j < toks.size() && toks[j].is_punct("(")) {
                    std::vector<std::vector<Token>> args;
                    std::vector<Token> cur; int depth = 0; std::size_t k = j + 1; bool ok = false;
                    for (; k < toks.size(); ++k) {
                        const Token& u = toks[k];
                        if (u.is_punct("(")) { ++depth; cur.push_back(u); }
                        else if (u.is_punct(")")) {
                            if (depth == 0) { args.push_back(std::move(cur)); ok = true; ++k; break; }
                            --depth; cur.push_back(u);
                        } else if (u.is_punct(",") && depth == 0) { args.push_back(std::move(cur)); cur.clear(); }
                        else if (!is_trivia(u)) cur.push_back(u);
                    }
                    if (ok) {
                        if (args.size() == 1 && args[0].empty() && m->params.empty() && !m->variadic)
                            args.clear();
                        std::vector<Token> repl = substitute(*m, args, t);
                        std::vector<Token> ex = fully_expand(std::move(repl));
                        for (auto& e : ex) out.push_back(e);
                        i = k;
                        continue;
                    }
                }
            }
        }
        out.push_back(t);
        ++i;
    }
    return out;
}

//------------------------------------------------------------------------------
Token Preprocessor::next() {
    for (;;) {
        Token t = pp_token();
        if (t.is_eof()) return t;
        if (t.kind == TokenKind::Identifier && !has_flag(t.flags, TokenFlags::NoExpand)) {
            if (++expand_guard_ > 5000000) {   // runaway safety net
                diags_.raise(core::Severity::Fatal, core::Category::Preprocess, kPpError,
                             "macro expansion limit exceeded", t.span);
                Token eof; eof.kind = TokenKind::EndOfFile; return eof;
            }
            if (try_expand(t)) continue;
        }
        ++stats_.tokens_out;
        return t;
    }
}

std::vector<Token> Preprocessor::run() {
    std::vector<Token> out;
    for (;;) {
        Token t = next();
        out.push_back(t);
        if (t.is_eof()) break;
    }
    return out;
}

}  // namespace cdi::frontend
