// profile/preprocessor_invoker.h - orchestrate one preprocess: (inputs) -> a .i (ADR-017 M2).
//
// PURPOSE
//   A thin orchestration layer over CompilerDriver. Given a compiler, a source file, include
//   directories, defines and an output directory, it decides WHERE the .i goes, invokes the
//   driver, and returns the produced translation unit. That is all.
//
//   CompilerDriver knows HOW to invoke a compiler. PreprocessorInvoker knows the small amount of
//   bookkeeping around one invocation (output-path derivation) - the part the driver deliberately
//   left to its caller (PreprocessRequest.output_path). It exists so later milestones
//   (TranslationUnitProvider) do not re-implement that bookkeeping.
//
// WHAT THIS IS NOT (by mandate)
//   It does not parse, analyse, understand C or macros, map sources, build harnesses, execute
//   tests, capture build systems, or read compile_commands.json. It orchestrates ONE preprocess.
//
// REUSE  All invocation, quoting and temp-handling is CompilerDriver's. This adds only path
//        derivation. No process-launch code appears here.
//
// DEPENDENCIES  profile/compiler_driver.h. No engine dependency.

#pragma once

#include "profile/compiler_driver.h"

#include <string>
#include <string_view>
#include <vector>

namespace cdi::profile {

// The inputs to one preprocess, minus the compiler mechanics the driver owns.
struct PreprocessJob {
    std::string              source_path;    // the .c to preprocess
    std::vector<std::string> include_dirs;
    std::vector<std::string> defines;        // NAME or NAME=VALUE
    std::string              extra_flags;    // verbatim; may be empty
    std::string              output_dir;     // directory the .i is written into (must exist)
};

class PreprocessorInvoker {
public:
    // Borrows the driver; the caller owns its lifetime. The invoker adds no compiler knowledge of
    // its own - it forwards to whichever driver it is given.
    PreprocessorInvoker(const CompilerDriver& driver, std::string compiler_path)
        : driver_(driver), compiler_path_(std::move(compiler_path)) {}

    // Produce a .i for `job`. The output path is derived from the source's stem inside
    // `job.output_dir` (e.g. queue.c -> <output_dir>/queue.i). Never throws; failure is in the
    // result's `ok`/`diagnostics`, straight from the driver.
    [[nodiscard]] PreprocessResult run(const PreprocessJob& job) const;

    // The output .i path this invoker would produce for a given source + output_dir. Exposed so a
    // caller can locate the artifact without re-deriving the rule.
    [[nodiscard]] static std::string output_path_for(std::string_view source_path,
                                                     std::string_view output_dir);

private:
    const CompilerDriver& driver_;
    std::string           compiler_path_;
};

}  // namespace cdi::profile
