// buildorchestrator/signature_builder.h - the two-axis signature model (P3 Stage 2, S2.2).
//
// compute_build_signature: the CODE axis - a deterministic hash of the canonical ENVIRONMENT DEFINITION
// (units, roles, search list, defines, compiler config, stub policy, coverage config) + the resolved
// toolchain identity. It reads ONLY the environment definition (its frozen signature). It NEVER reads
// test-case data - so a test-data edit leaves it unchanged (the primary ADR-028 guarantee).
//
// compute_data_fingerprint: the DATA axis - a per-unit hash of the TestProjects' TEST-CASE DATA
// (inputs + expected/oracle). Detects RESULT staleness; it is NEVER a build cache key.
//
// Hashing uses core::Hasher (deterministic, VERSIONED FNV-1a - RULE: hash fields explicitly, never raw
// struct bytes). Pure and deterministic: no filesystem, no compiler, no cache.
//
// DEPENDENCIES  build_signature.h + data_fingerprint.h + compiler_profile.h (ResolvedToolchain) +
//               product/test_environment.h + testmodel/test_case.h + core/hash.h + std.

#pragma once

#include "buildorchestrator/build_signature.h"
#include "buildorchestrator/compiler_profile.h"   // cdi::build::ResolvedToolchain
#include "buildorchestrator/data_fingerprint.h"

#include "product/test_environment.h"
#include "testmodel/test_case.h"                    // TestProject + kCurrentSchemaVersion

#include "core/hash.h"

#include <algorithm>
#include <cstdint>
#include <span>
#include <string>

namespace cdi::build {

// ------------------------------------------------------------------ CODE axis
[[nodiscard]] inline BuildSignature
compute_build_signature(const product::TestEnvironment& env, const ResolvedToolchain& rt) {
    core::Hasher h;

    // Units (order is user intent, preserved).
    h.write_u64(env.units.size());
    for (const product::Unit& u : env.units) { h.write_string(u.path); h.write_string(u.role); }

    // Search list (ordered).
    h.write_u64(env.search_list.source_dirs.size());
    for (const auto& d : env.search_list.source_dirs) h.write_string(d);
    h.write_u64(env.search_list.include_dirs.size());
    for (const auto& d : env.search_list.include_dirs) h.write_string(d);
    h.write_u64(env.search_list.defines.size());
    for (const auto& d : env.search_list.defines) h.write_string(d);

    // Compiler configuration (portable intent: profile NAME + flags + target model - never a path).
    h.write_string(env.compiler.profile);
    h.write_u64(env.compiler.flags.size());
    for (const auto& f : env.compiler.flags) h.write_string(f);
    h.write_i32(env.compiler.target.int_bits);
    h.write_i32(env.compiler.target.long_bits);
    h.write_i32(env.compiler.target.long_long_bits);
    h.write_i32(env.compiler.target.pointer_bits);
    h.write_u64(env.compiler.target.dialect.size());
    for (const auto& d : env.compiler.target.dialect) h.write_string(d);

    // Stub policy (ordered).
    h.write_u64(env.stub_decisions.size());
    for (const product::StubDecision& sd : env.stub_decisions) {
        h.write_string(sd.unit_path); h.write_string(sd.function); h.write_string(sd.state);
    }

    // Coverage configuration.
    h.write_string(env.coverage.kind);
    h.write_u64(env.coverage.exclusions.size());
    for (const auto& e : env.coverage.exclusions) h.write_string(e);

    BuildSignature sig;
    sig.code_hash         = h.finish();                       // portable, deterministic code-axis hash
    sig.toolchain_id      = rt.profile;                       // resolved toolchain profile id
    sig.toolchain_version = rt.compiler_path + "|" + rt.vcvars_path;   // machine-local toolchain marker
    sig.generator_version = "cdi-gen-schema-" + std::to_string(cdi::testmodel::kCurrentSchemaVersion);
    return sig;
}

// ------------------------------------------------------------------ DATA axis
namespace detail {
// Hash one project's TEST-CASE DATA only (inputs + oracle). Deliberately excludes cuts/stub_sigs (code).
[[nodiscard]] inline std::uint64_t hash_project_data(const cdi::testmodel::TestProject& p) {
    core::Hasher h;
    h.write_u64(p.cases.size());
    for (const cdi::testmodel::TestCase& tc : p.cases) {
        h.write_string(tc.name);
        h.write_string(tc.cut);
        h.write_u64(tc.inputs.size());
        for (const cdi::testmodel::InputValue& in : tc.inputs) {
            h.write_enum(in.kind);
            h.write_string(in.target);
            h.write_string(in.type_text);
            h.write_string(in.value);
        }
        const cdi::testmodel::OracleSpec& o = tc.oracle;
        h.write_u32(o.has_expected_return ? 1u : 0u);
        h.write_u64(static_cast<std::uint64_t>(o.expected_return));
        h.write_u64(o.expected_globals.size());
        for (const auto& [name, val] : o.expected_globals) {
            h.write_string(name); h.write_u64(static_cast<std::uint64_t>(val));
        }
        h.write_string(o.user_expression);

        // M6 Phase 0 (completes ADR-030): stub configuration is RUNTIME BEHAVIOUR, so it belongs to the
        // DATA axis - both the legacy single-return config and the M5 rich config. It is fingerprinted
        // here and NEVER enters BuildSignature. (Generated code is never fingerprinted - only behaviour.)
        h.write_u64(tc.stubs.size());
        for (const cdi::testmodel::StubConfig& st : tc.stubs) {
            h.write_string(st.name);
            h.write_u32(st.configure_return ? 1u : 0u);
            h.write_u64(static_cast<std::uint64_t>(st.return_value));
            h.write_u32(st.expect_called ? 1u : 0u);
            h.write_u64(static_cast<std::uint64_t>(st.expected_call_count));
            h.write_u64(st.return_sequence.size());
            for (long long v : st.return_sequence) h.write_u64(static_cast<std::uint64_t>(v));
            h.write_u64(st.arg_rules.size());
            for (const auto& r : st.arg_rules) {
                h.write_i32(r.arg_index);
                h.write_u64(static_cast<std::uint64_t>(r.arg_value));
                h.write_u64(static_cast<std::uint64_t>(r.return_value));
            }
            h.write_u32(st.has_min_calls ? 1u : 0u); h.write_u64(static_cast<std::uint64_t>(st.min_calls));
            h.write_u32(st.has_max_calls ? 1u : 0u); h.write_u64(static_cast<std::uint64_t>(st.max_calls));
        }
        h.write_u64(tc.expected_call_order.size());
        for (const std::string& n : tc.expected_call_order) h.write_string(n);
    }
    return h.finish();
}
}  // namespace detail

[[nodiscard]] inline DataFingerprint
compute_data_fingerprint(std::span<const cdi::testmodel::TestProject> projects) {
    DataFingerprint fp;
    fp.per_unit.reserve(projects.size());
    for (const cdi::testmodel::TestProject& p : projects)
        fp.per_unit.emplace_back(p.source_unit, detail::hash_project_data(p));
    std::sort(fp.per_unit.begin(), fp.per_unit.end());   // sorted by source_unit (unique keys per env)
    return fp;
}

}  // namespace cdi::build
