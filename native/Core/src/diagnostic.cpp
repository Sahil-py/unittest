#include "core/diagnostic.h"

#include "core/utf8.h"

#include <algorithm>
#include <cassert>

namespace cdi::core {

const char* to_string(Severity s) noexcept {
    switch (s) {
        case Severity::Hint:    return "hint";
        case Severity::Info:    return "info";
        case Severity::Warning: return "warning";
        case Severity::Error:   return "error";
        case Severity::Fatal:   return "fatal";
    }
    return "unknown";
}

const char* to_string(Category c) noexcept {
    switch (c) {
        case Category::Internal:          return "internal";
        case Category::Configuration:     return "configuration";
        case Category::Profile:           return "profile";
        case Category::Preprocess:        return "preprocess";
        case Category::Parse:             return "parse";
        case Category::Semantic:          return "semantic";
        case Category::InterfaceAnalysis: return "interface-analysis";
        case Category::Generation:        return "generation";
        case Category::Build:             return "build";
        case Category::Link:              return "link";
        case Category::Execution:         return "execution";
        case Category::Coverage:          return "coverage";
        case Category::Plugin:            return "plugin";
        case Category::StaticAnalysis:    return "static-analysis";
    }
    return "unknown";
}

const char* to_string(Origin o) noexcept {
    switch (o) {
        case Origin::Engine:    return "engine";
        case Origin::Toolchain: return "toolchain";
        case Origin::Plugin:    return "plugin";
    }
    return "unknown";
}

//------------------------------------------------------------------------------
// Diagnostic::stable_hash
//
// Hashed FIELD BY FIELD. Never as raw struct bytes.
//
// Hashing `*this` with memcpy semantics would fold in the ALIGNMENT PADDING between
// members - uninitialised bytes whose contents are whatever was previously on the stack.
// The hash would then differ between runs, and the failure would be intermittent and
// essentially impossible to reproduce. This is the nastiest determinism bug in C++, and
// the only defence is to never write the code that causes it.
//
// Deliberately EXCLUDED from the hash:
//   - occurrence_count : it is a RESULT of dedup, so including it would make the key
//                        depend on the thing the key is used to compute. Circular.
//   - related spans    : secondary context, not identity. Two diagnostics that differ
//                        only in a "see also" note are the same diagnostic.
//   - native_code      : Toolchain-specific noise; the normalized `code` is the identity.
//------------------------------------------------------------------------------
std::uint64_t Diagnostic::stable_hash() const noexcept {
    Hasher h;
    h.write_enum(severity);
    h.write_enum(category);
    h.write_enum(origin);
    h.write_string(code.view());
    h.write_string(message);

    // The span, field by field - NOT as bytes (SourceSpan has no padding today, but
    // relying on that would make this code silently wrong the day a field is added).
    h.write_u32(static_cast<std::uint32_t>(primary.file));
    h.write_u32(primary.byte_start);
    h.write_u32(primary.byte_end);

    return h.finish();
}

//------------------------------------------------------------------------------
// normalize_message
//------------------------------------------------------------------------------
namespace {

// Is this a Windows drive-letter path? "C:\..." or "C:/..."
bool starts_windows_abs_path(std::string_view s, std::size_t i) noexcept {
    return i + 2 < s.size() &&
           utf8::is_alpha(s[i]) &&
           s[i + 1] == ':' &&
           (s[i + 2] == '\\' || s[i + 2] == '/');
}

bool is_path_char(char c) noexcept {
    return !utf8::is_space(c) && c != '"' && c != '\'' && c != ')' && c != ',' && c != ';';
}

}  // namespace

std::string DiagnosticSink::normalize_message(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());

    std::size_t i = 0;
    bool pending_space = false;

    while (i < raw.size()) {
        const char c = raw[i];

        // Collapse ALL whitespace runs (spaces, tabs, newlines, CR) to a single space.
        //
        // Tool output is full of embedded newlines and inconsistent indentation, and two
        // messages differing only in whitespace would hash differently, defeating dedup.
        // Structure belongs in the fields; prose belongs on one line.
        if (utf8::is_space(c)) {
            pending_space = !out.empty();
            ++i;
            continue;
        }

        // Strip ABSOLUTE PATHS.
        //
        // An absolute path is machine-specific: "C:\Users\sahil\..." on my box,
        // "/home/build/..." on CI. Persisting it makes the message nondeterministic and
        // leaks the developer's directory layout into shipped artifacts.
        //
        // The location belongs in `primary` as STRUCTURED DATA, not in prose. We replace
        // the path with its basename, which is stable and still useful to a human.
        // A POSIX absolute path starts at a BOUNDARY - the start of the message, or after a
        // character that cannot be part of a path (space, quote, bracket). Without that check any
        // interior '/' looked like the start of an absolute path, so a RELATIVE path was truncated
        // to its last component: "cannot find include 'gone/missing.h'" normalised to
        // "...'gonemissing.h'", naming a file that does not exist. `looks_nondeterministic` below
        // has always used the boundary rule (it only tests m[0]); this brings the two into
        // agreement rather than inventing a new one.
        const bool win_abs  = starts_windows_abs_path(raw, i);
        const bool at_boundary = (i == 0) || !is_path_char(raw[i - 1]);
        const bool unix_abs = (c == '/') && at_boundary &&
                              (i + 1 < raw.size()) && is_path_char(raw[i + 1]);

        if (win_abs || unix_abs) {
            std::size_t start = i;
            std::size_t end   = i;
            while (end < raw.size() && is_path_char(raw[end])) ++end;

            std::string_view path = raw.substr(start, end - start);

            // Keep only the basename.
            std::size_t slash = path.find_last_of("/\\");
            std::string_view base =
                (slash == std::string_view::npos) ? path : path.substr(slash + 1);

            if (pending_space) { out.push_back(' '); pending_space = false; }
            out.append(base);
            i = end;
            continue;
        }

        if (pending_space) { out.push_back(' '); pending_space = false; }
        out.push_back(c);
        ++i;
    }

    return out;
}

bool DiagnosticSink::looks_nondeterministic(std::string_view m) noexcept {
    for (std::size_t i = 0; i < m.size(); ++i) {
        if (starts_windows_abs_path(m, i)) return true;
    }
    // A leading '/' followed by a path character is a POSIX absolute path.
    if (!m.empty() && m[0] == '/' && m.size() > 1 && is_path_char(m[1])) return true;
    return false;
}

//------------------------------------------------------------------------------
// raise
//------------------------------------------------------------------------------
void DiagnosticSink::raise(Diagnostic d) {
    ++total_raised_;

    d.message = normalize_message(d.message);

    // In debug, fail LOUDLY if a nondeterministic message got through. A silent D1
    // violation would surface months later as an unreproducible CI flake, and nobody
    // would connect it to this line.
    assert(!looks_nondeterministic(d.message) &&
           "diagnostic message still contains an absolute path after normalization");

    if (is_blocking(d.severity)) ++blocking_count_;
    if (d.severity == Severity::Fatal) ++fatal_count_;

    // DEDUP. An identical normalized diagnostic increments the existing one's count
    // rather than appending a duplicate.
    //
    // O(1) via a hash index (dedup_index_), added under ADR-014 G1 after M3 measured the
    // original linear scan at O(n^2) - minutes for a 10k-diagnostic storm in a debug build.
    // The index feeds ONLY this lookup; output order still comes from sorted() (G3: no
    // determinism impact - a collision is resolved by comparing full stable_hash below).
    const std::uint64_t key = d.stable_hash();
    if (auto it = dedup_index_.find(key); it != dedup_index_.end()) {
        // Guard against a (astronomically unlikely) 64-bit collision by confirming the
        // stored item truly shares the hash - stable_hash IS the identity here, so this is
        // a belt-and-braces check that costs nothing on the common path.
        Diagnostic& existing = items_[it->second];
        if (existing.stable_hash() == key) {
            ++existing.occurrence_count;
            return;   // NOT a new item - no re-sort needed
        }
    }

    // Cap storage. A pathological file can raise hundreds of thousands of diagnostics;
    // storing them all exhausts memory to tell the user something they knew after the
    // first twenty. We stop STORING but keep COUNTING, so total_raised() stays honest.
    if (items_.size() >= kMaxStored) {
        truncated_ = true;
        return;
    }

    dedup_index_.emplace(key, items_.size());   // index BEFORE the push (size == new index)
    items_.push_back(std::move(d));
    sorted_ = false;
}

void DiagnosticSink::raise(Severity sev, Category cat, DiagCode code,
                           std::string message, SourceSpan span) {
    Diagnostic d;
    d.severity = sev;
    d.category = cat;
    d.code     = code;
    d.message  = std::move(message);
    d.primary  = span;
    raise(std::move(d));
}

std::size_t DiagnosticSink::count(Severity s) const noexcept {
    std::size_t n = 0;
    for (const Diagnostic& d : items_) {
        if (d.severity == s) ++n;
    }
    return n;
}

//------------------------------------------------------------------------------
// sorted
//
// DETERMINISTIC ORDER. Never insertion order.
//
// Insertion order depends on thread scheduling. If it reached the output, two runs of
// the same input would produce different bytes - which is exactly the D1 violation this
// design exists to prevent. So we sort by content, with a total order and no ties left
// to chance.
//------------------------------------------------------------------------------
const std::vector<Diagnostic>& DiagnosticSink::sorted() {
    if (!sorted_) {
        std::stable_sort(items_.begin(), items_.end(),
            [](const Diagnostic& a, const Diagnostic& b) {
                // 1. Location. Diagnostics without a span sort first (project-wide
                //    problems belong at the top, not scattered through the file).
                if (a.primary.file != b.primary.file) {
                    return static_cast<std::uint32_t>(a.primary.file) <
                           static_cast<std::uint32_t>(b.primary.file);
                }
                if (a.primary.byte_start != b.primary.byte_start) {
                    return a.primary.byte_start < b.primary.byte_start;
                }
                if (a.primary.byte_end != b.primary.byte_end) {
                    return a.primary.byte_end < b.primary.byte_end;
                }
                // 2. Code.
                const std::string_view ca = a.code.view();
                const std::string_view cb = b.code.view();
                if (ca != cb) return ca < cb;

                // 3. Severity (most severe first at the same location).
                if (a.severity != b.severity) {
                    return static_cast<int>(a.severity) > static_cast<int>(b.severity);
                }
                // 4. Message - the final tiebreak, so the order is TOTAL. Without this,
                //    two diagnostics identical in every other field could swap places
                //    between runs.
                return a.message < b.message;
            });
        // The sort reordered items_, so the dedup index's positions are now stale. Rebuild
        // it, so a raise() AFTER a sorted() call still dedups correctly. (Cheap: it happens
        // at most once per batch, guarded by sorted_.)
        dedup_index_.clear();
        for (std::size_t i = 0; i < items_.size(); ++i) {
            dedup_index_.emplace(items_[i].stable_hash(), i);
        }
        sorted_ = true;
    }
    return items_;
}

//------------------------------------------------------------------------------
// content_hash - the executable form of the determinism promise.
//------------------------------------------------------------------------------
std::uint64_t DiagnosticSink::content_hash() {
    const std::vector<Diagnostic>& v = sorted();   // sort FIRST: order must be canonical

    Hasher h;
    h.write_u64(static_cast<std::uint64_t>(v.size()));
    for (const Diagnostic& d : v) {
        h.write_u64(d.stable_hash());
        h.write_u32(d.occurrence_count);   // part of the observable result
    }
    return h.finish();
}

void DiagnosticSink::clear() noexcept {
    items_.clear();
    dedup_index_.clear();
    sorted_         = false;
    blocking_count_ = 0;
    fatal_count_    = 0;
    total_raised_   = 0;
    truncated_      = false;
}

}  // namespace cdi::core
