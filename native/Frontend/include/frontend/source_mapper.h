// frontend/source_mapper.h - map a .i byte offset to its ORIGINAL (file, line) (ADR-017 M4).
//
// PURPOSE
//   A compiler-preprocessed translation unit (.i) is a rearrangement of many original files, its
//   physical layout unrelated to any of them. The preprocessor recorded linemarkers (M3) that say
//   "code at physical offset P onward came from original file F starting at line L". SourceMapper
//   is the ONLY place that interprets those markers: given a physical byte offset in the .i, it
//   returns the original source location.
//
// THE INVARIANT IT UPHOLDS (established in M3)
//   Line numbers are NOT authoritative inside the frontend - token spans carry byte offsets, not
//   lines. So the QUERY is always a byte offset. SourceMapper derives the original LINE; no other
//   module fabricates one. Physical .i lines are computed on demand from the .i text via
//   SourceManager::line_col (which IS authoritative - it scans the buffer), never from token spans.
//
// WHAT IT DOES NOT DO (by mandate)
//   No parsing, no preprocessing, no diagnostics, no reporting, no semantic analysis, no coverage.
//   It does not inspect tokens or the AST. It reads only the LineMarker side-channel + the .i text.
//   Future diagnostics/coverage/reporting modules will CONSUME it; it depends on none of them.
//
// DEPENDENCIES  core (FileId), frontend/line_marker.h, frontend/source_manager.h.

#pragma once

#include "core/source_location.h"
#include "frontend/line_marker.h"
#include "frontend/source_manager.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace cdi::frontend {

// The original location a .i offset maps back to. `known() == false` when the offset precedes any
// linemarker (e.g. compiler/predefined preamble) - reported honestly, never guessed.
struct OriginalLocation {
    std::string_view file;          // original source file (from the marker); empty if unknown
    std::uint32_t    line = 0;      // original 1-based line; 0 if unknown

    [[nodiscard]] bool known() const noexcept { return line != 0; }
};

class SourceMapper {
public:
    // Build from the .i file and the markers captured while preprocessing it (M3). The markers are
    // sorted by physical offset defensively, so the caller need not pre-sort. `sm` and the .i
    // buffer must outlive this mapper.
    SourceMapper(const SourceManager& sm, core::FileId i_file, std::vector<LineMarker> markers);

    // Map a physical byte offset in the .i to its original (file, line). Deterministic; O(log n)
    // in the number of markers plus the cost of one SourceManager::line_col.
    [[nodiscard]] OriginalLocation map(std::uint32_t physical_offset) const;

    // The number of linemarkers this mapper was built from (for tests/diagnostics of the mapper).
    [[nodiscard]] std::size_t marker_count() const noexcept { return markers_.size(); }

private:
    const SourceManager&    sm_;
    core::FileId            i_file_;
    std::vector<LineMarker> markers_;   // sorted ascending by physical_offset
};

}  // namespace cdi::frontend
