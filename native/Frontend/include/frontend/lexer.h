// frontend/lexer.h - raw source bytes -> preprocessing tokens (C17 translation phase 3).
//
// PURPOSE
//   Turn one source buffer into a stream of pp-tokens with exact byte spans. This is the
//   only component that reads raw characters; everything above it works in tokens.
//
// RESPONSIBILITY (and the boundary that keeps it honest)
//   Phase-3 lexing ONLY: whitespace, line-splicing (phase 2, folded in here), comments,
//   identifiers, pp-numbers, char/string literals, and punctuators (incl. digraphs).
//   It does NOT: classify keywords (an identifier is an identifier until AFTER preprocessing
//   - a macro can produce `int`), resolve includes, or expand macros. So the lexer is
//   COMPILER-INDEPENDENT by construction: it never consults a CompilerProfile. Keyword and
//   attribute classification happens at the parser boundary, where the profile teaches it.
//
// HEADER NAMES
//   `<stdio.h>` is only a single token inside `#include`. The bare lexer therefore does NOT
//   produce HeaderName; the preprocessor, which alone knows it is in an #include, calls
//   lex_header_name() to grab it. Outside that context `<` is just a punctuator.
//
// DEPENDENCIES  Core (SourceSpan, DiagnosticSink, utf8). frontend/token.
//
// THREAD SAFETY  One Lexer per buffer; not shared. Holds a cursor. Cheap to construct.

#pragma once

#include "core/diagnostic.h"
#include "core/source_location.h"
#include "frontend/token.h"

#include <string_view>
#include <vector>

namespace cdi::frontend {

class Lexer {
public:
    // `text` must outlive the lexer AND every token it produces (token.text views into it).
    Lexer(core::FileId file, std::string_view text, core::DiagnosticSink* diags = nullptr)
        : file_(file), text_(text), diags_(diags) {}

    // Produce the next pp-token. Returns an EndOfFile token forever once exhausted.
    // Comments and NewLines ARE returned (the preprocessor needs them); a caller that wants
    // a "clean" stream filters them.
    [[nodiscard]] Token next();

    // Lex a header-name in #include context: after the preprocessor has consumed `# include`
    // it calls this to read `<...>` or `"..."` as ONE HeaderName token. Returns false (and
    // leaves the cursor put) if the next non-space char is neither `<` nor `"`.
    [[nodiscard]] bool lex_header_name(Token& out);

    // Tokenise the whole buffer. Convenience for tests and the corpus harness.
    [[nodiscard]] std::vector<Token> tokenize();

    [[nodiscard]] bool at_end() const noexcept { return pos_ >= text_.size(); }
    [[nodiscard]] std::uint32_t error_count() const noexcept { return error_count_; }

private:
    // --- cursor helpers (line-splice aware) ---
    char peek(std::size_t ahead = 0) const noexcept;
    char cur() const noexcept { return pos_ < text_.size() ? text_[pos_] : '\0'; }
    void advance() noexcept;                       // one logical char, folding \<newline>
    [[nodiscard]] bool eat(char c) noexcept;       // advance if cur()==c

    // How many raw bytes a `\`-newline splice occupies at `i` (0 if none): handles \\\n and
    // \\\r\n. Folded away so tokens span the raw bytes but their text reads spliced.
    std::size_t splice_len(std::size_t i) const noexcept;

    Token make(TokenKind kind, std::uint32_t start) noexcept;
    Token lex_identifier(std::uint32_t start);
    Token lex_pp_number(std::uint32_t start);
    Token lex_char_or_string(std::uint32_t start, char quote);
    Token lex_block_comment(std::uint32_t start);
    Token lex_line_comment(std::uint32_t start);
    Token lex_punctuator(std::uint32_t start);   // Unknown-kind token if nothing matched
    void  error(std::string_view msg, std::uint32_t at);

    // Is the identifier at `start` actually an encoding prefix (L/u/U/u8) immediately
    // followed by ' or "? Returns the quote char, or '\0'.
    char prefixed_literal_quote(std::uint32_t start) const noexcept;

    core::FileId          file_;
    std::string_view      text_;
    core::DiagnosticSink* diags_ = nullptr;
    std::size_t           pos_     = 0;   // cursor; always left on a real char (splices skipped)
    std::size_t           tok_end_ = 0;   // byte just past the last REAL char consumed - the
                                          // token's end, EXCLUDING any trailing line-splice
    bool                  at_line_start_ = true;   // next token begins a logical line
    bool                  leading_space_ = false;  // whitespace/comment preceded next token
    bool                  spliced_       = false;  // a splice occurred inside the current token
    std::uint32_t         error_count_   = 0;
};

}  // namespace cdi::frontend
