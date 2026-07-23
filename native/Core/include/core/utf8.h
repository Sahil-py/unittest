// Core/utf8.h - UTF-8 utilities.
//
// ===========================================================================
// THE LOCALE TRAP - read this before writing any string code in this engine.
// ===========================================================================
//
// NEVER use <cctype> (::tolower, ::toupper, ::isalpha, ::isspace) on source text.
//
// They are LOCALE-DEPENDENT. Their behaviour changes with the machine's locale, which
// means the same source file lexes differently on different developers' machines.
//
// The canonical example: in a Turkish locale, tolower('I') is NOT 'i' - it is the
// dotless 'i' (U+0131). So a case-insensitive keyword comparison silently stops
// matching "IF"/"if", on that machine only, and the bug is invisible everywhere else.
//
// This is not folklore. It has broken real compilers and real build systems.
//
// It is also a DETERMINISM (D1) violation: identical inputs must produce byte-identical
// output on every machine. A locale-dependent lexer cannot promise that.
//
// So: this header provides locale-INVARIANT primitives, and the engine uses these and
// nothing else. C source is ASCII-structured; the invariant versions are also faster,
// because they are three comparisons instead of a table lookup through a locale object.
// ===========================================================================

#pragma once

#include "core/expected.h"
#include "core/status.h"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace cdi::core::utf8 {

// ---------------------------------------------------------------------------
// Locale-invariant ASCII classification.
//
// These are the ONLY character predicates the engine may use.
// ---------------------------------------------------------------------------

[[nodiscard]] constexpr bool is_ascii(char c) noexcept {
    return static_cast<unsigned char>(c) < 0x80u;
}

[[nodiscard]] constexpr bool is_digit(char c) noexcept {
    return c >= '0' && c <= '9';
}

[[nodiscard]] constexpr bool is_hex_digit(char c) noexcept {
    return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

[[nodiscard]] constexpr bool is_alpha(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

[[nodiscard]] constexpr bool is_alnum(char c) noexcept {
    return is_alpha(c) || is_digit(c);
}

// C identifiers: [A-Za-z_][A-Za-z0-9_]*
[[nodiscard]] constexpr bool is_ident_start(char c) noexcept {
    return is_alpha(c) || c == '_';
}

[[nodiscard]] constexpr bool is_ident_continue(char c) noexcept {
    return is_alnum(c) || c == '_';
}

// Horizontal whitespace only. Newlines are NOT whitespace to a lexer that must track
// lines - conflating them is how line numbers silently drift.
[[nodiscard]] constexpr bool is_horizontal_space(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\v' || c == '\f';
}

[[nodiscard]] constexpr bool is_newline(char c) noexcept {
    return c == '\n' || c == '\r';
}

[[nodiscard]] constexpr bool is_space(char c) noexcept {
    return is_horizontal_space(c) || is_newline(c);
}

// Locale-invariant lowercase. ASCII only, by design.
[[nodiscard]] constexpr char to_lower_ascii(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

[[nodiscard]] constexpr char to_upper_ascii(char c) noexcept {
    return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c;
}

// Locale-invariant case-insensitive compare. ASCII only.
[[nodiscard]] constexpr bool equals_ignore_case_ascii(std::string_view a,
                                                      std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (to_lower_ascii(a[i]) != to_lower_ascii(b[i])) return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// UTF-8 decoding.
//
// Strict. We REJECT what a permissive decoder would silently accept:
//   - overlong encodings   (a shorter encoding existed; a classic security bypass)
//   - surrogates U+D800..U+DFFF (not valid in UTF-8; a UTF-16 artefact)
//   - anything above U+10FFFF
//
// Why strict? Because the alternative is silently accepting two different byte sequences
// as the "same" text - and then two byte-different files produce identical output, which
// breaks content-addressed caching in the most confusing way imaginable.
// ---------------------------------------------------------------------------

inline constexpr char32_t kReplacementChar = 0xFFFD;
inline constexpr char32_t kMaxCodepoint    = 0x10FFFF;

struct Decoded {
    char32_t      codepoint = 0;
    std::uint32_t length    = 0;  // bytes consumed (1..4)
};

// Decode one codepoint at `pos`. Returns MalformedInput on invalid UTF-8.
[[nodiscard]] Result<Decoded> decode(std::string_view text, std::size_t pos) noexcept;

// Validate an entire buffer. Returns the byte offset of the first invalid sequence,
// or Status::Ok if the whole buffer is well-formed UTF-8.
[[nodiscard]] Status validate(std::string_view text, std::size_t* first_bad = nullptr) noexcept;

// Bytes needed to encode a codepoint (0 if the codepoint is invalid).
[[nodiscard]] constexpr std::uint32_t encoded_length(char32_t cp) noexcept {
    if (cp < 0x80)      return 1;
    if (cp < 0x800)     return 2;
    if (cp < 0x10000)   return 3;
    if (cp <= kMaxCodepoint) return 4;
    return 0;
}

// True if this byte starts a codepoint (i.e. is not a continuation byte 10xxxxxx).
// Useful for stepping backwards through UTF-8 without re-scanning from the start.
[[nodiscard]] constexpr bool is_boundary(char c) noexcept {
    return (static_cast<unsigned char>(c) & 0xC0u) != 0x80u;
}

// Count codepoints. O(n). Returns MalformedInput on invalid UTF-8.
//
// NOTE: this is NOT what `column` in SourceLocation uses - that is a BYTE column, on
// purpose (see source_location.h). This exists for presentation, not for the hot path.
[[nodiscard]] Result<std::size_t> count_codepoints(std::string_view text) noexcept;

// Strip a UTF-8 BOM if present. Real-world files - especially from Windows editors -
// carry one, and a lexer that treats it as an identifier character produces a baffling
// error on line 1 of a perfectly valid file.
[[nodiscard]] std::string_view strip_bom(std::string_view text) noexcept;

}  // namespace cdi::core::utf8
