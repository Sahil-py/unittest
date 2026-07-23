// source_mapper.cpp - offset -> original (file, line) via the M3 linemarker side-channel.

#include "frontend/source_mapper.h"

#include <algorithm>

namespace cdi::frontend {

SourceMapper::SourceMapper(const SourceManager& sm, core::FileId i_file,
                           std::vector<LineMarker> markers)
    : sm_(sm), i_file_(i_file), markers_(std::move(markers)) {
    // Markers are recorded in encounter order (already ascending), but sort defensively so the
    // binary search below holds regardless of how the caller obtained them.
    std::stable_sort(markers_.begin(), markers_.end(),
                     [](const LineMarker& a, const LineMarker& b) {
                         return a.physical_offset < b.physical_offset;
                     });
}

OriginalLocation SourceMapper::map(std::uint32_t physical_offset) const {
    if (markers_.empty()) return {};

    // The applicable marker is the last one at or before this offset.
    auto it = std::upper_bound(markers_.begin(), markers_.end(), physical_offset,
                               [](std::uint32_t off, const LineMarker& m) {
                                   return off < m.physical_offset;
                               });
    if (it == markers_.begin()) return {};   // before any marker: no honest mapping
    const LineMarker& m = *(it - 1);

    // The marker sits on some physical .i line; the code it governs begins on the NEXT physical
    // line and maps to m.presumed_line. A query N physical lines further advances the original
    // line by N. Physical lines come from the .i text (authoritative), never from token spans.
    const std::uint32_t marker_line = sm_.line_col(i_file_, m.physical_offset).line;
    const std::uint32_t query_line  = sm_.line_col(i_file_, physical_offset).line;

    OriginalLocation loc;
    loc.file = m.file;
    // delta == query_line - marker_line: 1 for the first governed line (-> presumed_line).
    if (query_line <= marker_line) {
        loc.line = m.presumed_line;   // same/earlier physical line as the marker: best-effort base
    } else {
        loc.line = m.presumed_line + (query_line - marker_line - 1);
    }
    return loc;
}

}  // namespace cdi::frontend
