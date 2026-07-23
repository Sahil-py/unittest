// compiler_driver.cpp - GccDriver: invoke `gcc -E`, return the .i (ADR-017 M1).
//
// Reuses profile/process_launch.{h,cpp} - the SAME spawn/quoting code the DWARF backend uses.
// No new process-launch logic is introduced here.

#include "profile/compiler_driver.h"

#include "profile/process_launch.h"

namespace cdi::profile {

namespace {

// Quote a path for the command line (handles spaces).
std::string q(const std::string& s) { return "\"" + s + "\""; }

// Quote and normalise the EXECUTABLE token to backslashes (CreateProcess requirement).
std::string qe(const std::string& s) { return "\"" + to_backslash(s) + "\""; }

}  // namespace

bool GccDriver::available(const std::string& compiler_path) const {
    return file_exists(compiler_path);
}

PreprocessResult GccDriver::preprocess(const PreprocessRequest& req) const {
    PreprocessResult r;
    r.output_path = req.output_path;

    if (!available(req.compiler_path)) { r.diagnostics = "compiler not found: " + req.compiler_path; return r; }
    if (!file_exists(req.source_path)) { r.diagnostics = "source not found: " + req.source_path; return r; }

    // gcc <extra> -E <-I...> <-D...> -o <out.i> <src.c>
    //   -E              : preprocess only
    //   -o <out.i>      : write the .i to a file, so stdout/stderr carry only diagnostics
    std::string cmd = qe(req.compiler_path);
    if (!req.extra_flags.empty()) cmd += " " + req.extra_flags;
    cmd += " -E";
    for (const std::string& inc : req.include_dirs) cmd += " -I" + q(inc);
    for (const std::string& def : req.defines)      cmd += " -D" + def;
    cmd += " -o " + q(req.output_path) + " " + q(req.source_path);

    // Capture the child's stdout+stderr (diagnostics only, since -o took the .i) to a temp file.
    const std::string diag_path = req.output_path + ".diag.txt";
    r.exit_code = run(cmd, req.working_dir, diag_path);
    r.diagnostics = read_file(diag_path);

    r.ok = (r.exit_code == 0) && file_exists(req.output_path);
    return r;
}

}  // namespace cdi::profile
