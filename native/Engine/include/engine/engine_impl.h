// Engine - internal header. NOT part of the public ABI.
//
// The public contract is native/include/candoit_abi.h. Nothing in THIS file may ever
// appear there: C# must never learn what cdi_engine_s actually is.
//
// This is the definition behind the opaque handle. Keeping it private is what lets us
// change the engine's guts for ten years without breaking a single deployed binary.

#pragma once

#include "engine/engine_facade.h"
#include "testmodel/test_case.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>

namespace cdi::engine {

// Magic value stamped into every live engine instance.
//
// Purpose: turn use-after-free from SILENT MEMORY CORRUPTION into a detectable,
// reportable error. Without it, a C# caller passing a stale handle scribbles over
// whatever now occupies that address, and the crash surfaces somewhere else entirely,
// hours later. With it, we return CDI_STATUS_INVALID_HANDLE and say so.
//
// Cheap insurance against the single most common class of native-interop bug.
inline constexpr std::uint32_t kEngineMagic = 0x43444931u;  // "CDI1"

// Poison written over the magic on shutdown, so a reused-after-free handle is
// recognisable rather than merely wrong.
inline constexpr std::uint32_t kEngineDead = 0xDEADCD11u;

// Project handle magic (same use-after-free protection as the engine handle).
inline constexpr std::uint32_t kProjectMagic = 0x43444a31u;  // "CDJ1"
inline constexpr std::uint32_t kProjectDead  = 0xDEADCDA1u;

}  // namespace cdi::engine

// The real definition behind the opaque `cdi_engine` handle.
//
// Declared at global scope with C linkage semantics to match the ABI's
// `typedef struct cdi_engine_s* cdi_engine;`
struct cdi_engine_s {
    std::uint32_t magic;        // kEngineMagic while alive; kEngineDead once destroyed
    std::uint32_t abi_version;  // the version the caller handshook with

    // M18A: the facade behind the public engine API. Lazily created; enumerates the real
    // compiler profiles and execution backends and creates/opens projects.
    std::unique_ptr<cdi::engine::Facade> facade;
};

// The real definition behind the opaque `cdi_project` handle (M18A). Holds the canonical
// TestProject; future M18 phases populate it via parser/strategy/generation ABOVE the boundary.
struct cdi_project_s {
    std::uint32_t                 magic;
    cdi::testmodel::TestProject   project;
    std::vector<std::string>              sources;    // M18B: imported source file paths
    std::vector<std::string>              include_dirs;  // M18B: header search dirs for #include
    // TOOLCHAIN CONFIGURATION (P2): the compiler the user explicitly chose, and the preprocessor
    // definitions + build flags that go with it. Certification requires this be DECLARED, not
    // guessed - a run must be able to state exactly which toolchain and configuration produced it,
    // and the same configuration drives BOTH analysis (which #if branches survive) and execution
    // (how the harness is built). Empty backend_id = "let the engine pick", the pre-config default.
    std::string                           backend_id;    // chosen execution backend, e.g. "gcc"
    std::string                           compiler_path; // explicit compiler path (empty = discover)
    std::vector<std::string>              defines;       // preprocessor defines, "NAME" or "NAME=VALUE"
    std::vector<std::string>              compiler_flags;// extra build flags, verbatim
    // Whether generation should INSTRUMENT the CUT for coverage. A project-level setting, not a
    // per-call flag, because coverage is a property of how an environment is built - which is also
    // where P2's CoverageConfiguration will eventually carry it from.
    bool                                  coverage_enabled = false;
    std::vector<cdi::engine::AnalyzedFunction> functions;  // M18B: results of Analyze
    cdi::engine::AnalysisSummary               summary;    // M18B: aggregate metrics
    std::vector<cdi::engine::DependencyRef>    deps;       // M18B: external dependencies
    std::vector<cdi::engine::ComplexFunction>  complex;    // M18B: most complex functions
    std::vector<cdi::engine::GlobalVar>        globals;    // M18B: global variables
    std::vector<cdi::engine::TypeInfo>         types;      // M18B: struct/union/enum/typedef
    // M18D: generated tests, keyed by function-under-test. Generation is per-CUT, so this only
    // holds the functions the user actually asked for.
    std::map<std::string, cdi::engine::GeneratedTests> tests;
    // M18E: the Test Plan per function - HOW to test it, before any test exists.
    std::map<std::string, cdi::engine::FunctionPlan> plans;
};
