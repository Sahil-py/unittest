// Core/source_location.h - where something is in the source.
//
// ---------------------------------------------------------------------------
// THE HOT-PATH DECISION, stated once, here:
//
//   SourceSpan carries a FileId (uint32), NOT an EntityId (a string).
//
// An IDM EntityId is a string like "fn:proj/src/util.c/checksum". If the lexer carried
// one of those in every token's span, we would never see 10 MB/s/core - we would be
// allocating and hashing strings millions of times per file.
//
//   INTERNAL (hot path)  : compact indices. FileId = uint32. Cache-friendly, no alloc.
//   BOUNDARY (lowering)  : compose the deterministic EntityId string from FileId + names.
//
// So EntityId is largely a SERIALIZATION concern, not a core vocabulary type. That is
// why it lives in M2B and not here - and why nothing in this header depends on it.
// ---------------------------------------------------------------------------
//
// SourceSpan mirrors the IDM's SourceSpan (byteStart/byteEnd/line/col), because the
// lossless-AST guarantee requires EXACT byte ranges: documentation generation, MISRA
// rules about comments, refactoring, and #line-fidelity in coverage instrumentation all
// die without them.

#pragma once

#include <cstdint>

namespace cdi::core {

// Identifies a file within one parse session. Compact by design.
//
// This is an INDEX, not an identity. It is meaningful only inside a session. The stable,
// content-derived EntityId is composed at the boundary.
enum class FileId : std::uint32_t { Invalid = 0 };

[[nodiscard]] constexpr bool is_valid(FileId id) noexcept {
    return id != FileId::Invalid;
}

// A single point in a file.
//
// Both a byte offset AND line/column are carried. That is not redundancy:
//   - byte offset : what the lexer actually works in; exact; cheap to advance.
//   - line/column : what a human reads, and what an editor needs to place a squiggle.
// Deriving one from the other on demand would mean re-scanning the file.
struct SourceLocation {
    FileId        file   = FileId::Invalid;
    std::uint32_t offset = 0;  // byte offset from the start of the file
    std::uint32_t line   = 0;  // 1-based. 0 means "unknown"
    std::uint32_t column = 0;  // 1-based, in BYTES (not codepoints - see note below)

    [[nodiscard]] constexpr bool valid() const noexcept {
        return file != FileId::Invalid;
    }

    // NOTE on `column`: it is a BYTE column, not a codepoint or grapheme column.
    // Deliberate. Byte columns are exact, cheap, and deterministic. Codepoint columns
    // require decoding, and grapheme columns require a Unicode table that changes
    // between Unicode versions - which would make our output non-reproducible across
    // library upgrades. Presentation layers can convert; the engine must not guess.

    friend constexpr bool operator==(const SourceLocation&, const SourceLocation&) = default;
};

// A half-open byte range [start, end) within ONE file.
struct SourceSpan {
    FileId        file        = FileId::Invalid;
    std::uint32_t byte_start  = 0;
    std::uint32_t byte_end    = 0;   // exclusive
    std::uint32_t start_line  = 0;
    std::uint32_t start_col   = 0;
    std::uint32_t end_line    = 0;
    std::uint32_t end_col     = 0;

    [[nodiscard]] constexpr bool valid() const noexcept {
        return file != FileId::Invalid && byte_end >= byte_start;
    }

    [[nodiscard]] constexpr std::uint32_t length() const noexcept {
        return byte_end - byte_start;
    }

    [[nodiscard]] constexpr bool empty() const noexcept {
        return byte_end == byte_start;
    }

    [[nodiscard]] constexpr SourceLocation start() const noexcept {
        return SourceLocation{file, byte_start, start_line, start_col};
    }

    [[nodiscard]] constexpr bool contains(const SourceSpan& other) const noexcept {
        return file == other.file &&
               byte_start <= other.byte_start &&
               byte_end   >= other.byte_end;
    }

    friend constexpr bool operator==(const SourceSpan&, const SourceSpan&) = default;
};

// Deterministic ordering. This is the sort key for diagnostics, and it is why two runs
// produce byte-identical output regardless of thread scheduling (invariant D1).
//
// Compares by (file, byte_start, byte_end) - NOT by line/column, which could disagree
// with the byte offsets if a caller populated them inconsistently. Byte offsets are the
// ground truth.
[[nodiscard]] constexpr bool span_less(const SourceSpan& a, const SourceSpan& b) noexcept {
    if (a.file != b.file) {
        return static_cast<std::uint32_t>(a.file) < static_cast<std::uint32_t>(b.file);
    }
    if (a.byte_start != b.byte_start) return a.byte_start < b.byte_start;
    return a.byte_end < b.byte_end;
}

}  // namespace cdi::core
