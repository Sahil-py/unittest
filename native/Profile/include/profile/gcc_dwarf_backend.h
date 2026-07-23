// profile/gcc_dwarf_backend.h - the GCC/DWARF validation backend.
//
// PURPOSE
//   Extract GROUND-TRUTH layout from a real GCC-family cross-compiler by compiling a probe
//   and reading its DWARF. This is what lets StandardCLayout reach Confidence::Verified.
//
// RESPONSIBILITY
//   Implement IValidationBackend for any gcc-like compiler that emits ELF/DWARF and an
//   objdump that can print it. Configured with the paths - not hard-coded to one install.
//
// DEPENDENCIES  Core, profile/compiler_invocation, profile/probe_generator. Plus the OS
//   (spawn a process, read a file) - confined to the .cpp.
//
// THREAD SAFETY
//   Each observe() call is self-contained: unique temp files, its own subprocess. Safe to
//   call concurrently. The object itself holds only immutable config.
//
// COMPLEXITY  Dominated by the external compiler. Runs in CI, never on a hot path.
//
// WHY THIS SHAPE (the mandate: "add TASKING ctc later without changing implementation")
//   The conformance suite depends on IValidationBackend, not on this class. A future
//   TaskingDwarfBackend implements the same interface; swapping the reference compiler is a
//   registration change. GCC validates StandardCLayout; it CANNOT validate TASKING layout
//   (different ABI - natural vs non-natural alignment), and this backend does not pretend
//   otherwise - it reports its own compiler id so the confidence trail stays honest.

#pragma once

#include "profile/compiler_invocation.h"
#include "profile/probe_generator.h"

#include <string>

namespace cdi::profile {

struct GccDwarfConfig {
    std::string compiler_path;   // e.g. tricore-elf-gcc.exe
    std::string objdump_path;    // an objdump that prints DWARF (--dwarf=info)
    std::string target_flag;     // e.g. "-mtc18" (may be empty)
    std::string temp_dir;        // scratch directory for probe.c / probe.o
    std::string compiler_id;     // for the confidence trail, e.g. "tricore-elf-gcc-11.3.1"
};

class GccDwarfBackend final : public IValidationBackend {
public:
    explicit GccDwarfBackend(GccDwarfConfig config);

    [[nodiscard]] std::string_view id() const noexcept override { return config_.compiler_id; }
    [[nodiscard]] bool available() const noexcept override;

    [[nodiscard]] core::Result<ObservedLayout> observe(const TypeDesc& type) override;

private:
    GccDwarfConfig  config_;
    CProbeGenerator probe_gen_;
};

}  // namespace cdi::profile
