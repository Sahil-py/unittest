// frontend/line_marker.h - a recognised compiler linemarker (ADR-017 M3).
//
// PURPOSE
//   Compiler-preprocessed translation units (.i) carry linemarkers that say "the code that
//   follows came from original file F, line L". The preprocessor already RECOGNISES these (a `#`
//   followed by a number is a GNU linemarker; `#line` is the ISO form) - it simply discarded them.
//   M3 CAPTURES them into this neutral record so a future SourceMapper (a later milestone) can map
//   .i positions back to original source.
//
//   This milestone does RECOGNITION + PRESERVATION only. It performs NO mapping, NO diagnostics,
//   NO reporting, and does not change tokenization.
//
// NEUTRALITY (ADR-017)
//   This record is compiler-independent: line, file, and neutral flags. The PARSING of a specific
//   textual form (GNU `# L "F" flags`, ISO `#line L "F"`, and later TASKING/IAR variants) happens
//   at the recognition site; every form produces this same record. No compiler-specific assumption
//   lives in the record itself, so new compiler formats add a parse branch, not a rewrite.

#pragma once

#include <cstdint>
#include <string_view>

namespace cdi::frontend {

// GNU linemarker flags, as a neutral bitmask (bit (n-1) set for GNU flag n). ISO `#line` -> 0.
enum LineMarkerFlags : std::uint32_t {
    LM_None       = 0u,
    LM_NewFile    = 1u << 0,   // GNU 1: start of a new file (e.g. after #include)
    LM_ReturnFile = 1u << 1,   // GNU 2: returning to a file (end of an include)
    LM_System     = 1u << 2,   // GNU 3: this is a system header
    LM_ExternC    = 1u << 3,   // GNU 4: this file should be treated as extern "C"
};

struct LineMarker {
    // Position of the marker IN THE .i, as a BYTE OFFSET. M4 records byte offsets, not line
    // numbers (span.start_line is 0 - the standing frontend limitation), so we preserve the
    // reliable datum the frontend actually provides rather than fabricate a line number. A future
    // SourceMapper maps a token's byte offset to (file, presumed_line) using these ordered markers.
    std::uint32_t    physical_offset = 0;
    std::uint32_t    presumed_line   = 0;   // the original line the FOLLOWING code maps to
    std::string_view file;                  // the original file the following code came from (unquoted)
    std::uint32_t    flags = LM_None;       // neutral bitmask of LineMarkerFlags
};

}  // namespace cdi::frontend
