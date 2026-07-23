// preprocessor_invoker.cpp - orchestrate one preprocess via CompilerDriver (ADR-017 M2).
//
// All the real work (spawn, quoting, temp files) is CompilerDriver's. This file adds only the
// output-path derivation the driver left to its caller.

#include "profile/preprocessor_invoker.h"

namespace cdi::profile {

namespace {

// Basename without directory, e.g. ".../src/queue.c" -> "queue.c".
std::string base_name(std::string_view path) {
    const std::size_t slash = path.find_last_of("/\\");
    return std::string(slash == std::string_view::npos ? path : path.substr(slash + 1));
}

// Replace the final extension with ".i", e.g. "queue.c" -> "queue.i". No extension -> append ".i".
std::string with_i_ext(const std::string& file) {
    const std::size_t dot = file.find_last_of('.');
    return (dot == std::string::npos ? file : file.substr(0, dot)) + ".i";
}

}  // namespace

std::string PreprocessorInvoker::output_path_for(std::string_view source_path,
                                                 std::string_view output_dir) {
    std::string dir(output_dir);
    if (!dir.empty() && dir.back() != '/' && dir.back() != '\\') dir += '/';
    return dir + with_i_ext(base_name(source_path));
}

PreprocessResult PreprocessorInvoker::run(const PreprocessJob& job) const {
    PreprocessRequest req;
    req.compiler_path = compiler_path_;
    req.source_path   = job.source_path;
    req.output_path   = output_path_for(job.source_path, job.output_dir);
    req.include_dirs  = job.include_dirs;
    req.defines       = job.defines;
    req.extra_flags   = job.extra_flags;
    req.working_dir   = job.output_dir;
    return driver_.preprocess(req);   // the driver owns everything from here
}

}  // namespace cdi::profile
