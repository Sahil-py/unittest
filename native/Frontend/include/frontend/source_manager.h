// frontend/source_manager.h - owns source buffers and maps FileId <-> path/content.
//
// PURPOSE
//   The single owner of every byte of source the frontend touches. Loads files, assigns a
//   compact FileId (Core's hot-path handle), keeps the buffer alive for the lifetime of the
//   session, and turns a byte offset back into a human line/column on demand.
//
// RESPONSIBILITY
//   File I/O and identity, nothing more. It does not lex, preprocess, or resolve includes -
//   include resolution is the preprocessor's job (it asks the SourceManager to load a path
//   once it has computed one). Keeping I/O here means the lexer/preprocessor are pure
//   functions over buffers and trivially testable from in-memory strings.
//
// DEPENDENCIES  Core (FileId, SourceSpan). Plus the OS for reading files (confined to .cpp).
//
// THREAD SAFETY
//   Not thread-safe for concurrent load(); one SourceManager per parse session. Reads of an
//   already-loaded buffer are safe to share (buffers are immutable once loaded).

#pragma once

#include "core/expected.h"
#include "core/source_location.h"
#include "core/status.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace cdi::frontend {

// A loaded source file: its path, its bytes, and a lazily-built line-start index.
struct SourceFile {
    core::FileId     id = core::FileId::Invalid;
    std::string      path;      // the path we loaded it from (as given)
    std::string      text;      // the full contents (owned; stable address via unique_ptr)

    // Byte offsets of the start of each line (line 1 starts at offset 0). Built on first
    // line/column query. Empty until then.
    std::vector<std::uint32_t> line_starts;
};

class SourceManager {
public:
    SourceManager() = default;
    SourceManager(const SourceManager&) = delete;
    SourceManager& operator=(const SourceManager&) = delete;

    // Load a file from disk. Returns its FileId. If the same absolute path was already
    // loaded, returns the existing id (so a header included twice shares one buffer).
    [[nodiscard]] core::Expected<core::FileId> load_file(std::string_view path);

    // Register an in-memory buffer as if it were a file. For tests and for pre-include text.
    // `name` is used for diagnostics and for the "current file directory" of includes.
    [[nodiscard]] core::FileId add_virtual_file(std::string_view name, std::string text);

    [[nodiscard]] bool has(core::FileId id) const noexcept {
        return static_cast<std::size_t>(id) != 0 &&
               static_cast<std::size_t>(id) <= files_.size();
    }

    [[nodiscard]] const SourceFile* get(core::FileId id) const noexcept;

    [[nodiscard]] std::string_view text_of(core::FileId id) const noexcept {
        const SourceFile* f = get(id);
        return f ? std::string_view(f->text) : std::string_view{};
    }
    [[nodiscard]] std::string_view path_of(core::FileId id) const noexcept {
        const SourceFile* f = get(id);
        return f ? std::string_view(f->path) : std::string_view{};
    }

    // Fill a SourceSpan's line/column fields from its byte range. Cheap after the first call
    // per file (binary search over a cached line index).
    void resolve_lines(core::SourceSpan& span) const;

    // (line, column) - both 1-based - for a byte offset in a file.
    struct LineCol { std::uint32_t line = 0; std::uint32_t column = 0; };
    [[nodiscard]] LineCol line_col(core::FileId id, std::uint32_t offset) const;

    [[nodiscard]] std::size_t file_count() const noexcept { return files_.size(); }

private:
    core::FileId add_locked(std::string path, std::string text);
    static void  build_line_index(SourceFile& f);

    // unique_ptr so a SourceFile's `text` has a STABLE address: string_views held by tokens
    // must stay valid as the vector grows. (A raw vector<SourceFile> would reallocate and
    // dangle every token's text - the nastiest kind of bug, invisible until the 17th header.)
    std::vector<std::unique_ptr<SourceFile>> files_;
};

}  // namespace cdi::frontend
