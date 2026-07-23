// execution/tasking_backend.h - TASKING (ctc) execution backend SKELETON (M17 / gated by M12).
//
// Implementation-complete architecture; VALIDATION PENDING a legitimate licensed ctc.exe. This
// backend performs compiler discovery, version detection, license detection, and build-command
// construction, and returns STRUCTURED diagnostics. It NEVER bypasses licensing, NEVER forges the
// TASKING run stamp, and NEVER fakes success: if ctc is absent or the license is not validated, it
// returns a structured Unavailable/InvalidConfiguration result. M12 will validate it unchanged once
// a licensed compiler is available.

#pragma once

#include "execution/execution_config.h"
#include "testmodel/execution_backend.h"

#include <string>

namespace cdi::execution {

class TaskingBackend final : public testmodel::IExecutionBackend {
public:
    explicit TaskingBackend(BackendConfig cfg = {});

    [[nodiscard]] std::string id() const override { return "tasking-ctc"; }
    // "available" means BOTH a ctc.exe was found AND its license validated. Absent a license we are
    // deliberately NOT available - we never execute unsupported/unlicensed paths.
    [[nodiscard]] bool available() const override { return ctc_found_ && license_ok_; }
    [[nodiscard]] testmodel::ExecutionResult run(const std::string& harness_source) override;

    [[nodiscard]] std::string name() const override { return "TASKING VX-toolset (ctc.exe)"; }
    [[nodiscard]] std::string version() const override { return version_; }
    // Declared capabilities (what the backend WOULD do once licensed); gated by available().
    [[nodiscard]] testmodel::BackendCapabilities capabilities() const override { return {true, true, false, false}; }
    [[nodiscard]] std::string diagnostics() const override;

    // Architecture completeness: the ctc build command this backend WOULD run (never executed here).
    [[nodiscard]] std::string build_command(const std::string& source_path) const;

    [[nodiscard]] bool ctc_found() const noexcept { return ctc_found_; }
    [[nodiscard]] bool license_ok() const noexcept { return license_ok_; }

private:
    std::string ctc_;         // resolved ctc path (empty if not found)
    std::string version_;
    std::vector<std::string> flags_;
    bool        ctc_found_ = false;
    bool        license_ok_ = false;
    std::string license_note_;
};

}  // namespace cdi::execution
