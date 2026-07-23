//==============================================================================
// P3 Stage 1 - Build Orchestrator skeleton: compiler profile registry, machine-local resolution,
// CompilerConfiguration -> BackendConfig translation, and the CDI-CONFIG-0013 hardening (unresolved
// compiler -> build error) INSIDE THE ORCHESTRATOR ONLY. Product and Engine are unchanged.
// NO build, NO execute, NO cache, NO state machine (later stages).
//==============================================================================

#include "buildorchestrator/build_config.h"
#include "buildorchestrator/compiler_profile.h"

#include "product/compiler_config.h"
#include "execution/execution_config.h"

#include "test_harness.h"

#include <string>

namespace {

using cdi::core::Status;

void test_p3o_resolve_empty_is_error() {
    TEST("P3 Stage1: an empty compiler profile does not resolve (build-time error, not invented)");
    auto r = cdi::build::resolve_profile("");
    CHECK(!r.has_value());
    CHECK(r.error() == Status::InvalidState);
}

void test_p3o_resolve_unknown_is_error() {
    TEST("P3 Stage1: an unknown compiler profile does not resolve (Unsupported; never invented)");
    auto r = cdi::build::resolve_profile("no-such-compiler-xyz");
    CHECK(!r.has_value());
    CHECK(r.error() == Status::Unsupported);
    CHECK(!cdi::build::is_known_profile("no-such-compiler-xyz"));
}

void test_p3o_known_profiles_recognized() {
    TEST("P3 Stage1: the registry recognizes the known profile names");
    CHECK(cdi::build::is_known_profile("gcc-host"));
    CHECK(cdi::build::is_known_profile("gcc"));
    CHECK(cdi::build::is_known_profile("host-msvc"));
    CHECK(!cdi::build::is_known_profile(""));
    CHECK(!cdi::build::is_known_profile("clang-weird"));
}

void test_p3o_resolve_known_profile_shape() {
    TEST("P3 Stage1: resolving a known profile yields a machine-local path OR a well-defined NotFound");
    for (const char* p : { "gcc-host", "host-msvc" }) {
        auto r = cdi::build::resolve_profile(p);
        if (r.has_value()) {
            CHECK(!r.value().compiler_path.empty());   // resolved to a machine-local toolchain (derived)
            CHECK(r.value().profile == p);
        } else {
            CHECK(r.error() == Status::NotFound);      // recognized but not installed here
        }
    }
}

void test_p3o_assemble_is_pure_and_deterministic() {
    TEST("P3 Stage1: assemble_backend_config maps intent -> BackendConfig deterministically");
    cdi::build::ResolvedToolchain rt;
    rt.profile = "gcc-host"; rt.compiler_path = "/opt/gcc/bin/gcc"; rt.host_executes = true;
    cdi::product::CompilerConfiguration cc;
    cc.profile = "gcc-host"; cc.flags = { "-std=c11", "-O0" };

    auto bc = cdi::build::assemble_backend_config(rt, cc, "work/env1");
    CHECK(bc.compiler_path == "/opt/gcc/bin/gcc");   // resolved path (derived, not from Product)
    CHECK(bc.extra_flags == cc.flags);               // per-environment flags mapped through
    CHECK(bc.working_dir == "work/env1");
    CHECK(cc.profile == "gcc-host");                 // Product config NOT mutated (const input)
    CHECK(cc.flags.size() == 2);
}

void test_p3o_hardening_empty_profile_is_build_error() {
    TEST("P3 Stage1: CDI-CONFIG-0013 hardens - an empty compiler profile is a BUILD ERROR here");
    cdi::product::CompilerConfiguration cc;          // profile empty (the P2 'no compiler' state)
    auto r = cdi::build::translate_build_config(cc, "w");
    CHECK(!r.has_value());
    CHECK(r.error() == Status::InvalidState);
}

void test_p3o_hardening_unresolvable_is_build_error() {
    TEST("P3 Stage1: an unresolvable profile is a build error, not an invented toolchain");
    cdi::product::CompilerConfiguration cc; cc.profile = "no-such-compiler-xyz";
    auto r = cdi::build::translate_build_config(cc, "w");
    CHECK(!r.has_value());
    CHECK(r.error() == Status::Unsupported);
}

void test_p3o_translate_resolved_yields_backendconfig() {
    TEST("P3 Stage1: a resolvable profile translates to a BackendConfig carrying the derived path");
    cdi::product::CompilerConfiguration cc; cc.profile = "gcc-host"; cc.flags = { "-O0" };
    auto r = cdi::build::translate_build_config(cc, "work/x");
    if (r.has_value()) {
        CHECK(!r.value().compiler_path.empty());     // resolved (derived, machine-local)
        CHECK(r.value().extra_flags == cc.flags);
        CHECK(r.value().working_dir == "work/x");
    } else {
        CHECK(r.error() == Status::NotFound);        // gcc not installed here -> build error, no invention
    }
}

}  // namespace

void run_p3_orchestrator_tests() {
    test_p3o_resolve_empty_is_error();
    test_p3o_resolve_unknown_is_error();
    test_p3o_known_profiles_recognized();
    test_p3o_resolve_known_profile_shape();
    test_p3o_assemble_is_pure_and_deterministic();
    test_p3o_hardening_empty_profile_is_build_error();
    test_p3o_hardening_unresolvable_is_build_error();
    test_p3o_translate_resolved_yields_backendconfig();
}
