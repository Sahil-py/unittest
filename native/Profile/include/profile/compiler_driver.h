// profile/compiler_driver.h - a thin wrapper around invoking a real compiler (ADR-017 M1).
//
// PURPOSE
//   The compiler is the source of truth for preprocessing (ADR-017). CompilerDriver is the ONLY
//   responsibility of that boundary that this milestone implements: invoke the compiler in
//   preprocess-only mode and return the produced translation unit (.i).
//
// WHAT THIS IS NOT (by mandate)
//   It does not parse, analyse, understand C or macros, map sources, build harnesses, execute
//   tests, or own a CompilerProfile. It is a process wrapper. Everything semantic lives elsewhere.
//
// SCOPE NARROWING vs the migration plan
//   The plan sketched `preprocess(...)` AND `build(...)`. This milestone implements preprocess()
//   ONLY - the task forbids harness building here, and "no abstractions before they are needed"
//   (ADR-017). build() is added at the milestone that first needs it (harness build), not now.
//
// DEPENDENCIES  profile/process_launch.h (shared launch machinery). No engine dependency.

#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace cdi::profile {

// A fully specified preprocess request. The driver does NOT discover any of this - a caller
// (later: BuildCapture) supplies it. Neutral data; no flag spellings are interpreted here.
struct PreprocessRequest {
    std::string              compiler_path;   // absolute path to the compiler executable
    std::string              source_path;     // the .c to preprocess
    std::string              output_path;     // where to write the .i
    std::vector<std::string> include_dirs;    // -I search paths
    std::vector<std::string> defines;         // NAME or NAME=VALUE (passed as -D)
    std::string              extra_flags;     // verbatim, e.g. a target flag; may be empty
    std::string              working_dir;     // may be empty
};

struct PreprocessResult {
    bool        ok          = false;   // exit code 0 AND the .i was produced
    int         exit_code   = -1;      // compiler exit code, or -1 on spawn failure
    std::string output_path;           // the produced .i (== request.output_path on success)
    std::string diagnostics;           // captured compiler stdout/stderr, for the caller to surface
};

// The neutral driver interface. One implementation per compiler family; GCC first.
class CompilerDriver {
public:
    virtual ~CompilerDriver() = default;

    // Stable identifier of this driver, e.g. "gcc".
    [[nodiscard]] virtual std::string_view id() const noexcept = 0;

    // True if the configured compiler executable is present and runnable.
    [[nodiscard]] virtual bool available(const std::string& compiler_path) const = 0;

    // Invoke the compiler in preprocess-only mode. Never throws; failure is reported in the result.
    [[nodiscard]] virtual PreprocessResult preprocess(const PreprocessRequest& req) const = 0;
};

// GCC (and GCC-compatible cross drivers). Uses `-E -o <out>` so the .i is written to a file and
// the child's stdout/stderr carry only diagnostics.
class GccDriver final : public CompilerDriver {
public:
    [[nodiscard]] std::string_view id() const noexcept override { return "gcc"; }
    [[nodiscard]] bool available(const std::string& compiler_path) const override;
    [[nodiscard]] PreprocessResult preprocess(const PreprocessRequest& req) const override;
};

}  // namespace cdi::profile
