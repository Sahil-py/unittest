#include "core/utf8.h"

namespace cdi::core::utf8 {

namespace {

// Continuation byte: 10xxxxxx
constexpr bool is_continuation(unsigned char b) noexcept {
    return (b & 0xC0u) == 0x80u;
}

}  // namespace

Result<Decoded> decode(std::string_view text, std::size_t pos) noexcept {
    if (pos >= text.size()) {
        return Status::OutOfRange;
    }

    const auto* p = reinterpret_cast<const unsigned char*>(text.data());
    const std::size_t avail = text.size() - pos;
    const unsigned char b0 = p[pos];

    // 1 byte: 0xxxxxxx  (ASCII - the overwhelmingly common case, so check it first)
    if (b0 < 0x80u) {
        return Decoded{static_cast<char32_t>(b0), 1};
    }

    // A continuation byte cannot START a codepoint. If we are here, the caller is
    // mid-sequence - which means the byte offset was wrong, not the data.
    if (is_continuation(b0)) {
        return Status::MalformedInput;
    }

    // 2 bytes: 110xxxxx 10xxxxxx
    if ((b0 & 0xE0u) == 0xC0u) {
        if (avail < 2 || !is_continuation(p[pos + 1])) return Status::MalformedInput;
        char32_t cp = static_cast<char32_t>(((b0 & 0x1Fu) << 6) | (p[pos + 1] & 0x3Fu));
        // OVERLONG: this codepoint fits in 1 byte, so a 2-byte encoding is invalid.
        // Accepting overlongs means two different byte sequences decode to the same
        // text - which silently breaks content-addressed caching, and is a classic
        // security bypass (an overlong '/' evades a naive path check).
        if (cp < 0x80) return Status::MalformedInput;
        return Decoded{cp, 2};
    }

    // 3 bytes: 1110xxxx 10xxxxxx 10xxxxxx
    if ((b0 & 0xF0u) == 0xE0u) {
        if (avail < 3 || !is_continuation(p[pos + 1]) || !is_continuation(p[pos + 2])) {
            return Status::MalformedInput;
        }
        char32_t cp = static_cast<char32_t>(((b0 & 0x0Fu) << 12) |
                                            ((p[pos + 1] & 0x3Fu) << 6) |
                                             (p[pos + 2] & 0x3Fu));
        if (cp < 0x800) return Status::MalformedInput;                    // overlong
        // SURROGATES are a UTF-16 artefact. They are not valid in UTF-8, and a decoder
        // that accepts them will happily produce text that cannot be re-encoded.
        if (cp >= 0xD800 && cp <= 0xDFFF) return Status::MalformedInput;
        return Decoded{cp, 3};
    }

    // 4 bytes: 11110xxx 10xxxxxx 10xxxxxx 10xxxxxx
    if ((b0 & 0xF8u) == 0xF0u) {
        if (avail < 4 || !is_continuation(p[pos + 1]) ||
            !is_continuation(p[pos + 2]) || !is_continuation(p[pos + 3])) {
            return Status::MalformedInput;
        }
        char32_t cp = static_cast<char32_t>(((b0 & 0x07u) << 18) |
                                            ((p[pos + 1] & 0x3Fu) << 12) |
                                            ((p[pos + 2] & 0x3Fu) << 6) |
                                             (p[pos + 3] & 0x3Fu));
        if (cp < 0x10000)      return Status::MalformedInput;   // overlong
        if (cp > kMaxCodepoint) return Status::MalformedInput;   // beyond Unicode
        return Decoded{cp, 4};
    }

    // 0xF8..0xFF never begin a valid UTF-8 sequence.
    return Status::MalformedInput;
}

Status validate(std::string_view text, std::size_t* first_bad) noexcept {
    std::size_t i = 0;
    while (i < text.size()) {
        Result<Decoded> r = decode(text, i);
        if (!r) {
            if (first_bad) *first_bad = i;
            return r.error();
        }
        i += r.value().length;
    }
    return Status::Ok;
}

Result<std::size_t> count_codepoints(std::string_view text) noexcept {
    std::size_t n = 0;
    std::size_t i = 0;
    while (i < text.size()) {
        Result<Decoded> r = decode(text, i);
        if (!r) return r.error();
        i += r.value().length;
        ++n;
    }
    return n;
}

std::string_view strip_bom(std::string_view text) noexcept {
    // UTF-8 BOM: EF BB BF. Windows editors add it routinely, and a lexer that treats it
    // as an identifier character reports a baffling error on line 1 of a perfectly valid
    // file. Strip it once, here, rather than defending against it everywhere.
    if (text.size() >= 3 &&
        static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF) {
        return text.substr(3);
    }
    return text;
}

}  // namespace cdi::core::utf8
