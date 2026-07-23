// testmodel/proc.h - run a helper batch file with NO visible console window.
//
// The backends probe toolchains and build/run harnesses via a .bat. Using std::system pops a
// console window each time (visible flicker, and it steals focus). This runs the same command
// hidden via CreateProcess(CREATE_NO_WINDOW) and returns the exit code.

#pragma once

#include <string>
#include <vector>

namespace cdi::testmodel {

// Runs "cmd /c <bat_path>" with a hidden window. Returns the process exit code, or -1 on failure.
int run_hidden_bat(const std::string& bat_path);

// Runs `command_line` (an executable + args) directly, hidden, in `work_dir`, with the child's
// stdout+stderr redirected to `out_path`. Waits up to `timeout_ms` (<= 0 = wait forever). On
// timeout, terminates only that child process and sets *timed_out = true (return value unspecified);
// otherwise returns the child's exit code and leaves *timed_out = false. `timed_out` may be null.
int run_process_timeout(const std::string& command_line, const std::string& work_dir,
                        const std::string& out_path, int timeout_ms, bool* timed_out);

// Extract the symbol names a linker reported as unresolved, deduplicated, in first-seen order.
//
// Link-time discovery is a RECOVERY step, never a replacement for static analysis: macro expansion,
// compiler transformations and runtime support can all introduce references that are absent from
// the parsed source, and the linker is the only place they become visible. Recognises the MSVC and
// GNU spellings so a backend does not have to care which toolchain produced the log.
[[nodiscard]] std::vector<std::string> parse_unresolved_symbols(const std::string& link_log);

// A scratch directory unique to THIS process and this call: "<TEMP>/<prefix>/<pid>_<n>".
//
// A fixed shared directory silently corrupts concurrent runs. Observed: the native suite and
// EngineCli both defaulted to <TEMP>/cdi_backend, and the suite's harness overwrote the CLI's
// mid-measurement - a query for uxQueueMessagesWaiting returned results for the suite's own
// `classify` CUT. Any measurement taken while another engine process ran was untrustworthy.
//
// The per-call counter matters as much as the pid: one process may hold several backends, and two
// of them sharing a directory reproduces the same defect inside a single run.
[[nodiscard]] std::string make_unique_work_dir(const std::string& prefix);

// Remove a directory created by make_unique_work_dir, and only that directory. Set CDI_KEEP_WORK
// to retain it - the harness, logs and executable are the evidence when diagnosing a failure, so
// discarding them by default would be its own kind of blindness.
void remove_work_dir(const std::string& dir);

}  // namespace cdi::testmodel
