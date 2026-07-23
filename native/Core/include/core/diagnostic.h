// Core/diagnostic.h - THE one error shape (ADR-008).
//
// ===========================================================================
// LAW L6: NO MODULE MAY DEFINE ITS OWN ERROR TYPE.
//
// Every error, warning, and note in the engine is a Diagnostic. Not an exception, not a
// bespoke ParseError struct, not a string. One shape.
//
// This is not tidiness. In v1.0 of the model, `Diagnostic` was REFERENCED but never
// DEFINED (review finding AR-15) - and the consequence would have been every module
// inventing its own error type, none of which could be aggregated, deduplicated,
// anchored to source, or made deterministic. That is a foundational gap, and it is why
// this type exists before the parser does.
// ===========================================================================
//
//
// AND THE DISTINCTION THAT MATTERS MOST
//
//   Status      = "THE OPERATION failed."           (OOM, cancelled, bad argument)
//   Diagnostic  = "THE USER'S CODE has a problem."  (parse error, MISRA violation)
//
// A MISRA violation is NOT an operation failure. The analysis SUCCEEDED - it
// successfully found 500 problems. Findings are DATA. Conflating the two is how tools
// end up unable to report findings because they modelled findings as errors.
//
//
// DETERMINISM (invariant D1) IS A PROPERTY OF THIS TYPE
//
// Two runs on the same input must produce a BYTE-IDENTICAL diagnostic set. That requires
// normalization (no paths, no timestamps, no locale), deterministic sorting, and stable
// content-hash identity. All three are enforced here, not left to callers - because a
// rule that every caller must remember is a rule that will be forgotten.

#pragma once

#include "core/hash.h"
#include "core/source_location.h"
#include "core/status.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace cdi::core {

// ---------------------------------------------------------------------------
// Severity - mirrors the IDM exactly.
// ---------------------------------------------------------------------------
enum class Severity : std::int32_t {
    Hint = 0,   // advisory
    Info,       // informational
    Warning,    // suspicious but usable - the pipeline proceeds
    Error,      // correctness is compromised - the owning entity is marked failed
    Fatal,      // the stage cannot continue - it aborts
};

// Only Error and Fatal may block a stage.
[[nodiscard]] constexpr bool is_blocking(Severity s) noexcept {
    return s == Severity::Error || s == Severity::Fatal;
}

[[nodiscard]] const char* to_string(Severity s) noexcept;

// ---------------------------------------------------------------------------
// Category - which pipeline concern raised it. Mirrors the IDM.
//
// Append-only. Never renumber: these values reach the ABI and get persisted.
// ---------------------------------------------------------------------------
enum class Category : std::int32_t {
    Internal = 0,       // an engine invariant broke - a bug on our side
    Configuration,
    Profile,
    Preprocess,
    Parse,
    Semantic,
    InterfaceAnalysis,
    Generation,
    Build,
    Link,
    Execution,
    Coverage,
    Plugin,
    // Future analysis plugins land here as new values, with new code namespaces
    // (CDI-MISRA-*, CDI-AUTOSAR-*). No new type, no new pipe, no ABI change.
    StaticAnalysis,
};

[[nodiscard]] const char* to_string(Category c) noexcept;

// ---------------------------------------------------------------------------
// Origin - who produced it.
// ---------------------------------------------------------------------------
enum class Origin : std::int32_t {
    Engine = 0,   // us
    Toolchain,    // an external compiler/linker, normalized into this shape
    Plugin,
    // NOTE: there is deliberately NO `Ai` value. The AI advisor may NEVER produce a
    // Diagnostic (ADR-004 / OI6). AI output is non-authoritative ADVICE; a Diagnostic is
    // deterministic evidence. Keeping AI out of this enum makes the rule structural
    // rather than something a code review has to catch.
};

[[nodiscard]] const char* to_string(Origin o) noexcept;

// ---------------------------------------------------------------------------
// A diagnostic code: "CDI-PARSE-0001".
//
// A pointer to a STRING LITERAL, not an owned string. Codes are compile-time constants,
// so this costs nothing to copy and never allocates - which matters when the parser is
// raising them in a hot loop.
// ---------------------------------------------------------------------------
struct DiagCode {
    const char* value = "CDI-UNKNOWN-0000";

    [[nodiscard]] constexpr std::string_view view() const noexcept { return value; }

    friend bool operator==(const DiagCode& a, const DiagCode& b) noexcept {
        return std::string_view(a.value) == std::string_view(b.value);
    }
};

// ---------------------------------------------------------------------------
// A related location ("previous definition was here").
// ---------------------------------------------------------------------------
struct RelatedSpan {
    SourceSpan  span;
    std::string note;
};

// ---------------------------------------------------------------------------
// The Diagnostic itself.
// ---------------------------------------------------------------------------
struct Diagnostic {
    Severity    severity = Severity::Error;
    Category    category = Category::Internal;
    Origin      origin   = Origin::Engine;
    DiagCode    code{};

    // The NORMALIZED, locale-invariant message. See DiagnosticSink for what normalization
    // guarantees, and why it is mandatory rather than advisory.
    std::string message;

    SourceSpan  primary{};                 // where the problem is. May be invalid for
                                           // project-wide diagnostics (e.g. Configuration).
    std::vector<RelatedSpan> related;

    // The external tool's own code, preserved verbatim ("E0021"). Empty for Engine origin.
    std::string native_code;

    // How many times this IDENTICAL diagnostic was raised. Set by the sink during dedup.
    // Reporting "this error occurred 4,000 times" beats emitting 4,000 records.
    std::uint32_t occurrence_count = 1;

    // Content hash over the normalized fields. This is the dedup key AND the seed for
    // the stable EntityId composed later at the boundary.
    //
    // Because it is derived from NORMALIZED CONTENT (never from a pointer, a timestamp,
    // or an insertion order), the same problem re-detected in a later revision produces
    // the SAME hash - which is what makes diagnostics diffable across revisions for free.
    [[nodiscard]] std::uint64_t stable_hash() const noexcept;
};

// ---------------------------------------------------------------------------
// DiagnosticSink - the single path through which diagnostics are raised.
//
// It exists so that normalization, dedup, and ordering are STRUCTURAL rather than
// something every caller must remember to do. A rule enforced by convention is a rule
// that decays; a rule enforced by the only available API does not.
// ---------------------------------------------------------------------------
class DiagnosticSink {
public:
    DiagnosticSink() = default;

    DiagnosticSink(const DiagnosticSink&)            = delete;
    DiagnosticSink& operator=(const DiagnosticSink&) = delete;
    DiagnosticSink(DiagnosticSink&&) noexcept        = default;
    DiagnosticSink& operator=(DiagnosticSink&&) noexcept = default;

    // Raise a diagnostic.
    //
    // Normalizes the message, then either appends it or - if an identical normalized
    // diagnostic already exists - increments that one's occurrence_count.
    void raise(Diagnostic d);

    // Convenience for the common case.
    void raise(Severity sev, Category cat, DiagCode code, std::string message,
               SourceSpan span = {});

    // True if any Error or Fatal has been raised. The stage gate.
    [[nodiscard]] bool has_blocking() const noexcept { return blocking_count_ > 0; }
    [[nodiscard]] bool has_fatal() const noexcept { return fatal_count_ > 0; }

    [[nodiscard]] std::size_t count() const noexcept { return items_.size(); }
    [[nodiscard]] std::size_t count(Severity s) const noexcept;

    // Returns the diagnostics in DETERMINISTIC order:
    //     (file, byte_start, byte_end, code, severity)
    //
    // Never in insertion order. Insertion order depends on thread scheduling, and letting
    // it reach the output would mean two runs of the same input produce different bytes -
    // which is precisely the D1 violation this whole design exists to prevent.
    [[nodiscard]] const std::vector<Diagnostic>& sorted();

    // A hash over the whole (sorted) set. Two runs on the same input MUST produce the
    // same value. This is the executable form of the determinism promise, and it is what
    // the CI double-run gate compares.
    [[nodiscard]] std::uint64_t content_hash();

    void clear() noexcept;

    // Cap on stored diagnostics. A pathological file can generate hundreds of thousands;
    // storing them all exhausts memory to tell the user something they already know after
    // the first twenty. Past the cap we keep counting (so the total is honest) but stop
    // storing.
    static constexpr std::size_t kMaxStored = 10000;
    [[nodiscard]] bool truncated() const noexcept { return truncated_; }
    [[nodiscard]] std::size_t total_raised() const noexcept { return total_raised_; }

    // ---------------------------------------------------------------------------
    // NORMALIZATION - mandatory, not advisory. (ADR-008 / D-05)
    //
    // Raw tool output is nondeterministic. It contains absolute paths that differ per
    // machine, timestamps that differ per run, PIDs, hostnames, and locale-dependent
    // text. If any of that reaches a persisted message, the diagnostic set differs
    // between runs - and invariant D1 is dead.
    //
    // This function is public so it can be TESTED directly, and so a Toolchain adapter
    // can pre-normalize before raising.
    //
    // What it does:
    //   - collapses all whitespace runs (including tabs/newlines) to single spaces
    //   - trims leading/trailing whitespace
    //   - strips Windows and POSIX ABSOLUTE PATHS, replacing them with the basename
    //     (the location belongs in `primary`, as structured data - never in prose)
    //
    // What it deliberately does NOT do: guess. If a message contains something we cannot
    // prove is nondeterministic, we keep it. Silently mangling a user's error text would
    // be worse than a determinism flake.
    // ---------------------------------------------------------------------------
    [[nodiscard]] static std::string normalize_message(std::string_view raw);

    // Detects text that MUST NOT survive into a persisted message. Used by the tests and
    // by a debug assertion in raise().
    [[nodiscard]] static bool looks_nondeterministic(std::string_view message) noexcept;

private:
    std::vector<Diagnostic> items_;

    // Dedup index: stable_hash -> index into items_.
    //
    // ADDED under ADR-014 governance G1 ("a measured performance problem"). The original
    // dedup was a linear scan - O(n) per raise, O(n^2) overall - which made a 10k-diagnostic
    // storm take minutes in a debug build (measured during M3). This index makes dedup O(1).
    //
    // DETERMINISM IS UNAFFECTED (G3): the map is used ONLY for the dedup lookup. It never
    // supplies iteration order to any output - sorted() sorts items_ independently. So the
    // hash-map's unspecified order cannot leak into a result. Same dedup outcome, same
    // ordering, same content hash as before - only faster.
    std::unordered_map<std::uint64_t, std::size_t> dedup_index_;

    bool          sorted_        = false;
    std::size_t   blocking_count_ = 0;
    std::size_t   fatal_count_   = 0;
    std::size_t   total_raised_  = 0;
    bool          truncated_     = false;
};

}  // namespace cdi::core
