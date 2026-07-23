// profile/process_launch.h - OS process launch + small file helpers.
//
// PURPOSE
//   The proven, OS-specific machinery for spawning a compiler with an explicit command line
//   (no shell, no injection surface) and reading its output. EXTRACTED from gcc_dwarf_backend so
//   that both the DWARF backend and the CompilerDriver (ADR-017) share ONE implementation rather
//   than duplicating process-launch and quoting logic.
//
//   This file owns nothing semantic. It does not know about compilers, C, or preprocessing.
//
// DEPENDENCIES  none (Core-free; std only).

#pragma once

#include <string>

namespace cdi::profile {

// Normalise forward slashes to backslashes. Windows CreateProcess treats a forward slash in the
// EXECUTABLE token as a switch delimiter; normalise the program token uniformly to be safe.
[[nodiscard]] std::string to_backslash(std::string s);

// True if the path names a readable file.
[[nodiscard]] bool file_exists(const std::string& path);

// Read a whole file as bytes; empty string if it cannot be opened.
[[nodiscard]] std::string read_file(const std::string& path);

// Run a program with an explicit command line, no shell. Optionally redirect the child's stdout
// (and stderr) to a file. Returns the exit code, or -1 on spawn failure. `stdout_file` empty ->
// inherit/discard. A 60s cap prevents a hung child from hanging the caller.
[[nodiscard]] int run(const std::string& cmdline, const std::string& working_dir,
                      const std::string& stdout_file = {});

}  // namespace cdi::profile
