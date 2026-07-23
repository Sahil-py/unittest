// buildorchestrator/gcc_compiler.h - GCC (host + cross) harness compiler (P3 Stage 2, S2.3).
//
// Compile-ONLY. A HOST gcc links an executable (+ -lwinmm for the FreeRTOS Win32-sim port); a CROSS gcc
// (tricore-elf-gcc, ...) compiles to an OBJECT only (host execution needs a target/sim backend). Cross vs
// host is decided by the compiler path (same heuristic as the GCC backend). Self-contained single-file
// harness: no -I include paths. Failure via core::Result (Status), never an exception.
//
// DEPENDENCIES  harness_compiler.h + fs_util.h + testmodel/proc.h + execution/execution_config.h.

#pragma once

#include "buildorchestrator/fs_util.h"
#include "buildorchestrator/harness_compiler.h"

#include "testmodel/proc.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace cdi::build {

// Pure command generation (unit-testable). Host: link to harness.exe + winmm. Cross: -c to harness.o.
[[nodiscard]] inline std::string
gcc_compile_bat(std::string_view work, std::string_view compiler,
                const std::vector<std::string>& flags, bool cross) {
    std::string extra;
    for (const std::string& f : flags) extra += " " + f;
    std::string bat = "@echo off\r\n";
    bat += "cd /d \"" + detail::backslash(work) + "\"\r\n";
    bat += "\"" + detail::backslash(compiler) + "\" -std=c11 -w" + extra;
    if (cross) bat += " -c harness.c -o harness.o > compile.log 2>&1\r\n";
    else       bat += " harness.c -o harness.exe -lwinmm > compile.log 2>&1\r\n";
    bat += "exit /b %errorlevel%\r\n";
    return bat;
}

class GccHarnessCompiler final : public IHarnessCompiler {
public:
    [[nodiscard]] std::string id() const override { return "gcc"; }

    [[nodiscard]] core::Result<CompiledExe>
    compile(const std::string& harness_source, const cdi::execution::BackendConfig& cfg,
            std::string_view work_dir) override {
        namespace fs = std::filesystem;
        std::error_code ec;
        const std::string work = std::string(work_dir);
        fs::create_directories(work, ec);

        if (cfg.compiler_path.empty()) return core::Status::NotFound;   // no toolchain configured
        const bool cross = detail::looks_cross(cfg.compiler_path);

        detail::write_file(detail::backslash(work + "/harness.c"), harness_source);
        const std::string bat = detail::backslash(work + "/build.bat");
        detail::write_file(bat, gcc_compile_bat(work, cfg.compiler_path, cfg.extra_flags, cross));

        const int rc = cdi::testmodel::run_hidden_bat(bat);
        const std::string log = detail::read_file(detail::backslash(work + "/compile.log"));
        const std::string out = detail::backslash(work + (cross ? "/harness.o" : "/harness.exe"));
        if (rc != 0 || !fs::exists(out, ec)) return core::Status::IoError;
        return CompiledExe{out, log, /*host_executes=*/!cross};
    }
};

}  // namespace cdi::build
