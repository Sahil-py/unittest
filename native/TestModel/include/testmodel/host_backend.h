// testmodel/host_backend.h - Host (MSVC cl.exe) execution backend (M10b).
//
// Compiles the single-file harness with cl.exe (via vcvars) and runs it. This is the first
// concrete IExecutionBackend; the engine depends only on the interface, never on this class.

#pragma once

#include "testmodel/execution_backend.h"

#include <string>
#include <vector>

namespace cdi::testmodel {

class HostMsvcBackend final : public IExecutionBackend {
public:
    // `vcvars_path` empty -> default VS2022 Community location (overridable by CDI_VCVARS).
    // `work_dir`     empty -> a scratch dir under TEMP.
    // `extra_flags`  extra cl.exe arguments, e.g. /I<dir> for the project's include search path.
    //                Mirrors BackendConfig::extra_flags, which GccBackend already consumes. Needed
    //                because a harness embeds the CUT's source, and real code keeps its #include
    //                directives - without the project's include dirs, list.c cannot find
    //                FreeRTOS.h and the harness does not compile.
    explicit HostMsvcBackend(std::string vcvars_path = {}, std::string work_dir = {},
                             std::vector<std::string> extra_flags = {});
    ~HostMsvcBackend() override;

    [[nodiscard]] std::string id() const override { return "host-msvc"; }
    [[nodiscard]] bool available() const override;
    [[nodiscard]] ExecutionResult run(const std::string& harness_source) override;

    [[nodiscard]] std::string name() const override { return "Host MSVC (cl.exe)"; }
    [[nodiscard]] std::string version() const override;
    [[nodiscard]] BackendCapabilities capabilities() const override { return {true, true, true, true}; }
    [[nodiscard]] std::string diagnostics() const override;

private:
    std::string vcvars_;
    std::string work_;
    std::vector<std::string> flags_;
    bool        owns_work_ = false;   // true when we created work_ and may remove it
};

}  // namespace cdi::testmodel
