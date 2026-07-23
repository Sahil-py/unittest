// buildorchestrator/compiler_profile.h - machine-local compiler profile resolution (P3 Stage 1).
//
// THE BUILD ORCHESTRATOR lives OUTSIDE Product and is the only component that bridges Product and Engine
// in the build direction (the build analogue of the P1 Analysis Adapter). This header resolves a
// portable compiler PROFILE NAME (persisted by Product, P2) to a concrete MACHINE-LOCAL toolchain by
// COMPOSING the Engine's existing backend discovery. (Constraint: do NOT modify the Engine.)
//
// Toolchain paths are DERIVED and machine-local - produced here, never persisted (Product holds only the
// profile name). This header OWNS the Engine includes; Product includes none of them.
//
// DEPENDENCIES  Product (none here), Engine (execution/testmodel backends), Core. Outside Product.

#pragma once

#include "execution/gcc_backend.h"       // cdi::execution::GccBackend (gcc-family discovery)
#include "testmodel/host_backend.h"      // cdi::testmodel::HostMsvcBackend (cl.exe via vcvars)

#include "core/expected.h"               // core::Result / core::Status

#include <cstdlib>
#include <string>
#include <string_view>

namespace cdi::build {

// A machine-local resolved toolchain. DERIVED, transient, never persisted (Product holds only intent).
struct ResolvedToolchain {
    std::string profile;         // the requested profile name
    std::string compiler_path;   // resolved compiler (machine-local path, or a command for vcvars/MSVC)
    std::string vcvars_path;     // MSVC only; else empty
    bool        host_executes = false;

    bool operator==(const ResolvedToolchain&) const = default;
};

// True for a profile name this registry recognizes (independent of whether it is installed here).
[[nodiscard]] inline bool is_known_profile(std::string_view profile) noexcept {
    return profile == "gcc-host" || profile == "gcc"
        || profile == "host-msvc" || profile == "msvc-host" || profile == "msvc";
}

// Resolve a profile NAME to a machine-local toolchain by composing Engine backend discovery. Returns an
// error rather than inventing a toolchain:
//   empty name                 -> InvalidState
//   known name, not installed  -> NotFound
//   unknown name               -> Unsupported
[[nodiscard]] inline core::Result<ResolvedToolchain> resolve_profile(std::string_view profile) {
    if (profile.empty()) return core::Status::InvalidState;

    if (profile == "gcc-host" || profile == "gcc") {
        cdi::execution::GccBackend gb;               // constructor discovers a gcc-family compiler
        if (gb.available())
            return ResolvedToolchain{std::string(profile), gb.compiler_path(),
                                     std::string{}, gb.host_executes()};
        return core::Status::NotFound;
    }

    if (profile == "host-msvc" || profile == "msvc-host" || profile == "msvc") {
        cdi::testmodel::HostMsvcBackend hb;          // discovers cl.exe via vcvars
        if (hb.available()) {
            const char* vc = std::getenv("CDI_VCVARS");   // machine-local; empty => backend default
            return ResolvedToolchain{std::string(profile), "cl.exe",
                                     vc ? std::string(vc) : std::string{}, true};
        }
        return core::Status::NotFound;
    }

    return core::Status::Unsupported;                // unknown profile name - never invented
}

}  // namespace cdi::build
