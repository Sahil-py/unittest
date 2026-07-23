// frontend/token.h - the preprocessing-token, the unit the frontend works in.
//
// PURPOSE
//   Represent one C "preprocessing token" (pp-token, C17 6.4): the lexer produces these,
//   the preprocessor rewrites streams of them (macro expansion, conditionals), and the
//   parser consumes them once keywords/numbers are classified.
//
// WHY PP-TOKENS (not "C tokens") COME FIRST
//   The C standard defines translation as pp-tokens FIRST, then conversion to tokens after
//   preprocessing. Macro expansion is defined on pp-tokens; `#` and `##` operate on them;
//   and only AFTER preprocessing does an identifier like `int` become a keyword. Modelling
//   this directly is what lets the preprocessor be correct AND compiler-independent - the
//   lexer never hard-codes a keyword; the profile classifies identifiers later (ADR-002).
//
// DEPENDENCIES  Core (SourceSpan). Nothing else - a token is a value type.
//
// THREAD SAFETY  A value type. Immutable once produced.

#pragma once

#include "core/source_location.h"

#include <cstdint>
#include <string_view>

namespace cdi::frontend {

// The pp-token categories (C17 6.4/1) plus the frontend's own control tokens.
enum class TokenKind : std::uint8_t {
    Unknown = 0,     // a stray byte that is none of the below (C's "each non-white-space
                     // character that cannot be one of the above"). Kept, never dropped.
    Identifier,      // identifier or keyword; the profile/parser classifies it later
    PpNumber,        // a preprocessing number (6.4.8): digits/./e+/... - refined to
                     // int/float only after preprocessing
    CharConstant,    // 'a', L'a', u'a', U'a', u8'a'
    StringLiteral,   // "..."  with optional encoding prefix
    HeaderName,      // <stdio.h> or "myinc.h" - ONLY lexed in #include context
    Punctuator,      // operators and punctuation (6.4.6), incl. digraphs
    Comment,         // /*...*/ or //...  - retained for the lossless-AST guarantee
    NewLine,         // significant to the preprocessor (ends a directive)
    EndOfFile,
};

[[nodiscard]] const char* to_string(TokenKind k) noexcept;

// Flags that the preprocessor needs and that a later phase cannot reconstruct cheaply.
enum class TokenFlags : std::uint8_t {
    None            = 0,
    StartOfLine     = 1 << 0,  // first token on its logical line (drives directive parsing)
    LeadingSpace    = 1 << 1,  // whitespace preceded it (matters for '#'-stringizing)
    FromMacro       = 1 << 2,  // produced by macro expansion (not raw source)
    HasEscapes      = 1 << 3,  // string/char literal contains backslash escapes
    HadLineSplice   = 1 << 4,  // a backslash-newline was spliced inside this token
    NoExpand        = 1 << 5,  // "blue paint": this identifier must not be macro-expanded
                               // again (it named a macro already being expanded)
};

[[nodiscard]] constexpr TokenFlags operator|(TokenFlags a, TokenFlags b) noexcept {
    return static_cast<TokenFlags>(static_cast<std::uint8_t>(a) | static_cast<std::uint8_t>(b));
}
[[nodiscard]] constexpr TokenFlags operator&(TokenFlags a, TokenFlags b) noexcept {
    return static_cast<TokenFlags>(static_cast<std::uint8_t>(a) & static_cast<std::uint8_t>(b));
}
constexpr TokenFlags& operator|=(TokenFlags& a, TokenFlags b) noexcept { a = a | b; return a; }
[[nodiscard]] constexpr bool has_flag(TokenFlags set, TokenFlags f) noexcept {
    return static_cast<std::uint8_t>(set & f) != 0;
}

// One preprocessing token.
//
// `text` is a VIEW into the source buffer (or, for macro output, into an arena-owned buffer).
// It never owns. That is what keeps lexing allocation-free on the hot path: a token is 24-ish
// bytes and copies trivially. The owning buffer outlives every token (SourceManager / arena).
struct Token {
    TokenKind        kind  = TokenKind::Unknown;
    TokenFlags       flags = TokenFlags::None;
    std::string_view text;         // the exact spelling, as it appears in source
    core::SourceSpan span;         // exact byte range (lossless-AST requirement)

    [[nodiscard]] bool is(TokenKind k) const noexcept { return kind == k; }
    [[nodiscard]] bool starts_line() const noexcept {
        return has_flag(flags, TokenFlags::StartOfLine);
    }
    [[nodiscard]] bool is_eof() const noexcept { return kind == TokenKind::EndOfFile; }

    // Convenience for the preprocessor/parser: is this the punctuator `p`?
    [[nodiscard]] bool is_punct(std::string_view p) const noexcept {
        return kind == TokenKind::Punctuator && text == p;
    }
};

}  // namespace cdi::frontend
