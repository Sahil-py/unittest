// buildorchestrator/msvc_compiler.h - MSVC (cl.exe via vcvars) harness compiler (P3 Stage 2, S2.3).
//
// Compile-ONLY (running the harness is S2.5): renders nothing, caches nothing, retries nothing. Reproduces
// the exact command the host backend uses (blocking-spec resolution 3), split from execution. All failure
// is reported via core::Result (Status), never an exception: an unavailable vcvars -> NotFound; a failed
// compile -> IoError (build_harness maps these to a BuildFailure and reads compile.log for diagnostics).
//
// DEPENDENCIES  harness_compiler.h + fs_util.h + testmodel/proc.h + execution/execution_config.h.

#pragma once

#include "buildorchestrator/fs_util.h"
#include "buildorchestrator/harness_compiler.h"

#include "testmodel/proc.h"                 // cdi::testmodel::run_hidden_bat

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace cdi::build {

// Pure command generation (unit-testable without running anything). Self-contained single-file harness:
// no /I include paths, no libraries. `/TC` = compile as C. Output + log land in the working directory.
[[nodiscard]] inline std::string
msvc_compile_bat(std::string_view work, std::string_view vcvars, const std::vector<std::string>& flags) {
    std::string extra;
    for (const std::string& f : flags) extra += " " + f;
    std::string bat = "@echo off\r\n";
    bat += "cd /d \"" + detail::backslash(work) + "\"\r\n";
    bat += "call \"" + detail::backslash(vcvars) + "\" >nul 2>&1\r\n";
    bat += "cl /nologo /std:c11 /w /TC" + extra + " harness.c /Fe:harness.exe > compile.log 2>&1\r\n";
    bat += "exit /b %errorlevel%\r\n";
    return bat;
}

class MsvcHarnessCompiler final : public IHarnessCompiler {
public:
    [[nodiscard]] std::string id() const override { return "msvc"; }

    [[nodiscard]] core::Result<CompiledExe>
    compile(const std::string& harness_source, const cdi::execution::BackendConfig& cfg,
            std::string_view work_dir) override {
        namespace fs = std::filesystem;
        std::error_code ec;
        const std::string work = std::string(work_dir);
        fs::create_directories(work, ec);

        const std::string vcvars = cfg.vcvars_path.empty() ? detail::default_vcvars() : cfg.vcvars_path;
        if (!fs::exists(vcvars, ec)) return core::Status::NotFound;   // toolchain unavailable (honest)

        detail::write_file(detail::backslash(work + "/harness.c"), harness_source);
        const std::string bat = detail::backslash(work + "/build.bat");
        detail::write_file(bat, msvc_compile_bat(work, vcvars, cfg.extra_flags));

        const int rc = cdi::testmodel::run_hidden_bat(bat);
        const std::string log = detail::read_file(detail::backslash(work + "/compile.log"));
        const std::string exe = detail::backslash(work + "/harness.exe");
        if (rc != 0 || !fs::exists(exe, ec)) return core::Status::IoError;   // compilation failed
        return CompiledExe{exe, log, /*host_executes=*/true};
    }
};

}  // namespace cdi::build
