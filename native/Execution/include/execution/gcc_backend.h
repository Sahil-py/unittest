// execution/gcc_backend.h - GCC execution backend (M17).
//
// This is NOT a GCC CompilerProfile. The frontend keeps parsing TASKING source; the GCC backend
// exists only to BUILD (and, on a host-executing gcc, run) the generated host-compatible harness.
// It discovers a gcc-family compiler (env CDI_GCC, then g++/gcc/clang/cc on PATH, then a TriCore
// cross-gcc). A HOST gcc advertises build+execute+coverage; a CROSS gcc (e.g. tricore-elf-gcc)
// advertises build+coverage and reports host execution as unsupported (that needs a target/sim
// backend) - discovered, never hard-coded with compiler if-statements above this seam.

#pragma once

#include "execution/execution_config.h"
#include "testmodel/execution_backend.h"

#include <string>
#include <vector>

namespace cdi::execution {

class GccBackend final : public testmodel::IExecutionBackend {
public:
    explicit GccBackend(BackendConfig cfg = {});
    ~GccBackend() override;

    [[nodiscard]] std::string id() const override { return "gcc"; }
    [[nodiscard]] bool available() const override { return !compiler_.empty(); }
    [[nodiscard]] testmodel::ExecutionResult run(const std::string& harness_source) override;

    [[nodiscard]] std::string name() const override;
    [[nodiscard]] std::string version() const override { return version_; }
    [[nodiscard]] testmodel::BackendCapabilities capabilities() const override;
    [[nodiscard]] std::string diagnostics() const override;

    [[nodiscard]] const std::string& compiler_path() const noexcept { return compiler_; }
    [[nodiscard]] bool host_executes() const noexcept { return host_exec_; }

private:
    std::string compiler_;    // resolved compiler (empty = unavailable)
    std::string version_;     // first line of --version
    std::string work_;
    std::vector<std::string> flags_;  // extra build flags
    bool        owns_work_ = false;   // true when we created work_ and may remove it
    bool        host_exec_ = false;   // produces host-runnable binaries
    int         timeout_ms_ = 3000;   // E3: per-test host execution deadline (<=0 = none)
};

}  // namespace cdi::execution
