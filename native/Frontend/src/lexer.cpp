#include "frontend/lexer.h"

#include "core/utf8.h"

namespace cdi::frontend {

namespace {
constexpr core::DiagCode kLexError{"CDI-LEX-0001"};
}  // namespace

const char* to_string(TokenKind k) noexcept {
    switch (k) {
        case TokenKind::Unknown:       return "unknown";
        case TokenKind::Identifier:    return "identifier";
        case TokenKind::PpNumber:      return "pp-number";
        case TokenKind::CharConstant:  return "char-constant";
        case TokenKind::StringLiteral: return "string-literal";
        case TokenKind::HeaderName:    return "header-name";
        case TokenKind::Punctuator:    return "punctuator";
        case TokenKind::Comment:       return "comment";
        case TokenKind::NewLine:       return "newline";
        case TokenKind::EndOfFile:     return "eof";
    }
    return "?";
}

//------------------------------------------------------------------------------
// Line-splicing (translation phase 2): a backslash immediately followed by a newline
// is deleted. We fold it into the cursor so token TEXT reads as if spliced, while token
// SPANS still cover the raw bytes (lossless-AST needs the real range).
//------------------------------------------------------------------------------
std::size_t Lexer::splice_len(std::size_t i) const noexcept {
    if (i >= text_.size() || text_[i] != '\\') return 0;
    if (i + 1 < text_.size() && text_[i + 1] == '\n') return 2;                  // \ \n
    if (i + 2 < text_.size() && text_[i + 1] == '\r' && text_[i + 2] == '\n')    // \ \r \n
        return 3;
    if (i + 1 < text_.size() && text_[i + 1] == '\r') return 2;                  // \ \r (old mac)
    return 0;
}

char Lexer::peek(std::size_t ahead) const noexcept {
    std::size_t i = pos_;
    // Skip splices, then `ahead` logical chars.
    for (;;) {
        std::size_t s = splice_len(i);
        if (s) { i += s; continue; }
        if (ahead == 0) break;
        if (i >= text_.size()) return '\0';
        ++i;
        --ahead;
    }
    return i < text_.size() ? text_[i] : '\0';
}

void Lexer::advance() noexcept {
    // Consume any splices sitting at the cursor first (a leading `\`-newline before the char).
    for (std::size_t s = splice_len(pos_); s; s = splice_len(pos_)) {
        pos_ += s;
        spliced_ = true;
    }
    if (pos_ < text_.size()) ++pos_;
    // The token's logical end is HERE - right after the real char, BEFORE any trailing splice.
    // Recording it separately is what stops a `;` that is followed by `\`-newline from
    // absorbing the splice into its text (which broke `is_punct(";")` in the parser).
    tok_end_ = pos_;
    // Now skip trailing splices so cur() sees the next real char, but do NOT extend tok_end_.
    for (std::size_t s = splice_len(pos_); s; s = splice_len(pos_)) {
        pos_ += s;
        spliced_ = true;
    }
}

bool Lexer::eat(char c) noexcept {
    if (cur() == c) { advance(); return true; }
    return false;
}

Token Lexer::make(TokenKind kind, std::uint32_t start) noexcept {
    // End at tok_end_ (last real char), never pos_ (which may have skipped a trailing splice).
    std::size_t end = (tok_end_ > start) ? tok_end_ : pos_;
    if (end < start) end = start;
    Token t;
    t.kind = kind;
    t.text = text_.substr(start, end - start);
    t.span = core::SourceSpan{file_, start, static_cast<std::uint32_t>(end), 0, 0, 0, 0};
    if (spliced_) t.flags |= TokenFlags::HadLineSplice;
    return t;
}

void Lexer::error(std::string_view msg, std::uint32_t at) {
    ++error_count_;
    if (diags_) {
        diags_->raise(core::Severity::Error, core::Category::Preprocess, kLexError,
                      std::string(msg),
                      core::SourceSpan{file_, at, at + 1, 0, 0, 0, 0});
    }
}

//------------------------------------------------------------------------------
char Lexer::prefixed_literal_quote(std::uint32_t start) const noexcept {
    const std::string_view id = text_.substr(start, pos_ - start);
    const bool is_prefix = (id == "L" || id == "u" || id == "U" || id == "u8");
    if (!is_prefix) return '\0';
    const char c = cur();
    return (c == '"' || c == '\'') ? c : '\0';
}

Token Lexer::lex_identifier(std::uint32_t start) {
    while (core::utf8::is_ident_continue(cur())) advance();
    // An identifier that is exactly an encoding prefix, immediately before a quote, begins a
    // char/string literal (L"...", u8"...", U'...').
    if (char q = prefixed_literal_quote(start)) {
        advance();   // consume the quote
        return lex_char_or_string(start, q);
    }
    return make(TokenKind::Identifier, start);
}

Token Lexer::lex_pp_number(std::uint32_t start) {
    // C17 6.4.8: after the first digit (or .digit), consume digits, identifier-nondigits,
    // '.', and an exponent 'e/E/p/P' followed by a sign.
    while (pos_ < text_.size()) {
        const char c = cur();
        if ((c == 'e' || c == 'E' || c == 'p' || c == 'P')) {
            const char n = peek(1);
            if (n == '+' || n == '-') { advance(); advance(); continue; }
        }
        if (core::utf8::is_ident_continue(c) || c == '.') { advance(); continue; }
        break;
    }
    return make(TokenKind::PpNumber, start);
}

Token Lexer::lex_char_or_string(std::uint32_t start, char quote) {
    TokenFlags escapes = TokenFlags::None;
    bool terminated = false;
    while (pos_ < text_.size()) {
        const char c = cur();
        if (c == '\\') {                       // escape: skip the next char verbatim
            escapes = TokenFlags::HasEscapes;
            advance();
            if (pos_ < text_.size()) advance();
            continue;
        }
        if (c == '\n' || c == '\r') break;     // unterminated (newline ends it)
        advance();
        if (c == quote) { terminated = true; break; }
    }
    Token t = make(quote == '"' ? TokenKind::StringLiteral : TokenKind::CharConstant, start);
    t.flags |= escapes;
    if (!terminated) error(quote == '"' ? "unterminated string literal"
                                        : "unterminated character constant", start);
    return t;
}

Token Lexer::lex_block_comment(std::uint32_t start) {
    advance();  // '/'
    advance();  // '*'
    bool closed = false;
    while (pos_ < text_.size()) {
        if (cur() == '*' && peek(1) == '/') { advance(); advance(); closed = true; break; }
        advance();
    }
    if (!closed) error("unterminated block comment", start);
    return make(TokenKind::Comment, start);
}

Token Lexer::lex_line_comment(std::uint32_t start) {
    advance();  // '/'
    advance();  // '/'
    while (pos_ < text_.size() && cur() != '\n' && cur() != '\r') advance();
    return make(TokenKind::Comment, start);
}

//------------------------------------------------------------------------------
// Punctuators (C17 6.4.6) - longest match, including multi-char operators and digraphs.
//------------------------------------------------------------------------------
Token Lexer::lex_punctuator(std::uint32_t start) {
    // Ordered longest-first. `rest` compares against the remaining (logical) text.
    static const std::string_view kPuncts[] = {
        "%:%:", "...", "<<=", ">>=",
        "->", "++", "--", "<<", ">>", "<=", ">=", "==", "!=", "&&", "||",
        "*=", "/=", "%=", "+=", "-=", "&=", "^=", "|=", "##",
        "<:", ":>", "<%", "%>", "%:",
        "[", "]", "(", ")", "{", "}", ".", "&", "*", "+", "-", "~", "!",
        "/", "%", "<", ">", "^", "|", "?", ":", ";", "=", ",", "#",
    };
    for (std::string_view p : kPuncts) {
        bool match = true;
        for (std::size_t k = 0; k < p.size(); ++k) {
            if (peek(k) != p[k]) { match = false; break; }
        }
        if (match) {
            for (std::size_t k = 0; k < p.size(); ++k) advance();
            return make(TokenKind::Punctuator, start);
        }
    }
    // Not a known punctuator: emit one Unknown byte (never drop input).
    advance();
    return make(TokenKind::Unknown, start);
}

//------------------------------------------------------------------------------
Token Lexer::next() {
    // Only the very first call can begin on a line-splice; skip it so cur() sees a real char.
    for (std::size_t s = splice_len(pos_); s; s = splice_len(pos_)) { pos_ += s; }
    for (;;) {
        // Horizontal whitespace: record and skip.
        if (core::utf8::is_horizontal_space(cur())) {
            leading_space_ = true;
            advance();
            continue;
        }

        const auto  start = static_cast<std::uint32_t>(pos_);
        const bool  sol   = at_line_start_;
        const bool  lsp   = leading_space_;
        spliced_ = false;

        auto finish = [&](Token t) {
            if (sol) t.flags |= TokenFlags::StartOfLine;
            if (lsp) t.flags |= TokenFlags::LeadingSpace;
            return t;
        };

        if (pos_ >= text_.size()) {
            at_line_start_ = false;
            return finish(make(TokenKind::EndOfFile, start));
        }

        const char c = cur();

        // Newline: a token (the preprocessor needs directive boundaries). Resets line state.
        if (c == '\n' || c == '\r') {
            if (c == '\r' && peek(1) == '\n') advance();
            advance();
            Token t = make(TokenKind::NewLine, start);
            if (sol) t.flags |= TokenFlags::StartOfLine;
            at_line_start_ = true;
            leading_space_ = false;
            return t;
        }

        at_line_start_ = false;
        leading_space_ = false;

        // Comments (retained; act as whitespace for the next token).
        if (c == '/' && peek(1) == '*') { leading_space_ = true; return finish(lex_block_comment(start)); }
        if (c == '/' && peek(1) == '/') { leading_space_ = true; return finish(lex_line_comment(start)); }

        if (core::utf8::is_ident_start(c)) return finish(lex_identifier(start));
        if (core::utf8::is_digit(c))       return finish(lex_pp_number(start));
        if (c == '.' && core::utf8::is_digit(peek(1))) return finish(lex_pp_number(start));
        if (c == '"' || c == '\'') { advance(); return finish(lex_char_or_string(start, c)); }

        return finish(lex_punctuator(start));
    }
}

bool Lexer::lex_header_name(Token& out) {
    while (core::utf8::is_horizontal_space(cur())) { leading_space_ = true; advance(); }
    const char c = cur();
    if (c != '<' && c != '"') return false;
    const auto start = static_cast<std::uint32_t>(pos_);
    const char close = (c == '<') ? '>' : '"';
    spliced_ = false;
    advance();
    bool terminated = false;
    while (pos_ < text_.size()) {
        const char d = cur();
        if (d == '\n' || d == '\r') break;
        advance();
        if (d == close) { terminated = true; break; }
    }
    out = make(TokenKind::HeaderName, start);
    at_line_start_ = false;
    if (!terminated) { error("unterminated header name", start); return true; }
    return true;
}

std::vector<Token> Lexer::tokenize() {
    std::vector<Token> out;
    for (;;) {
        Token t = next();
        out.push_back(t);
        if (t.kind == TokenKind::EndOfFile) break;
    }
    return out;
}

}  // namespace cdi::frontend
