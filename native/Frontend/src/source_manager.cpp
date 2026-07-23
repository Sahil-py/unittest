#include "frontend/source_manager.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>

namespace cdi::frontend {

namespace {

// Normalise a path to an absolute, lexically-canonical form for identity comparison, so the
// same header reached via different relative paths shares one buffer. We use lexically_normal
// (no filesystem access) plus absolute() - weakly, since a path may not exist yet when probed.
std::string canonical_key(std::string_view path) {
    std::error_code ec;
    std::filesystem::path p{std::string(path)};
    std::filesystem::path abs = std::filesystem::absolute(p, ec);
    if (ec) return std::string(path);
    return abs.lexically_normal().string();
}

}  // namespace

core::FileId SourceManager::add_locked(std::string path, std::string text) {
    auto sf = std::make_unique<SourceFile>();
    sf->path = std::move(path);
    sf->text = std::move(text);
    // FileId is 1-based; index 0 is Invalid. So id = size AFTER push.
    const auto id = static_cast<core::FileId>(files_.size() + 1);
    sf->id = id;
    files_.push_back(std::move(sf));
    return id;
}

core::Expected<core::FileId> SourceManager::load_file(std::string_view path) {
    const std::string key = canonical_key(path);

    // Already loaded? Share the buffer.
    for (const auto& f : files_) {
        if (canonical_key(f->path) == key) return f->id;
    }

    std::ifstream in(std::string(path), std::ios::binary);
    if (!in) return core::Status::NotFound;

    std::string text;
    in.seekg(0, std::ios::end);
    const std::streamoff sz = in.tellg();
    if (sz < 0) return core::Status::IoError;
    text.resize(static_cast<std::size_t>(sz));
    in.seekg(0, std::ios::beg);
    if (sz > 0) in.read(text.data(), sz);
    if (in.bad()) return core::Status::IoError;
    text.resize(static_cast<std::size_t>(in.gcount()));

    return add_locked(std::string(path), std::move(text));
}

core::FileId SourceManager::add_virtual_file(std::string_view name, std::string text) {
    return add_locked(std::string(name), std::move(text));
}

const SourceFile* SourceManager::get(core::FileId id) const noexcept {
    const auto idx = static_cast<std::size_t>(id);
    if (idx == 0 || idx > files_.size()) return nullptr;
    return files_[idx - 1].get();
}

void SourceManager::build_line_index(SourceFile& f) {
    f.line_starts.clear();
    f.line_starts.push_back(0);   // line 1 starts at byte 0
    const std::string& t = f.text;
    for (std::uint32_t i = 0; i < t.size(); ++i) {
        if (t[i] == '\n' && i + 1 <= t.size()) {
            f.line_starts.push_back(i + 1);
        }
    }
}

SourceManager::LineCol SourceManager::line_col(core::FileId id, std::uint32_t offset) const {
    const SourceFile* cf = get(id);
    if (!cf) return {};
    SourceFile& f = const_cast<SourceFile&>(*cf);   // lazy index build; logically const
    if (f.line_starts.empty()) build_line_index(f);

    // Largest line_start <= offset.
    auto it = std::upper_bound(f.line_starts.begin(), f.line_starts.end(), offset);
    const std::size_t line_idx = (it == f.line_starts.begin())
                                     ? 0
                                     : static_cast<std::size_t>(it - f.line_starts.begin() - 1);
    const std::uint32_t line   = static_cast<std::uint32_t>(line_idx + 1);
    const std::uint32_t column = offset - f.line_starts[line_idx] + 1;
    return {line, column};
}

void SourceManager::resolve_lines(core::SourceSpan& span) const {
    if (!core::is_valid(span.file)) return;
    const LineCol s = line_col(span.file, span.byte_start);
    const LineCol e = line_col(span.file, span.byte_end);
    span.start_line = s.line;
    span.start_col  = s.column;
    span.end_line   = e.line;
    span.end_col    = e.column;
}

}  // namespace cdi::frontend
