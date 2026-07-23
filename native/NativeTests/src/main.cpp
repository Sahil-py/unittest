//==============================================================================
// NativeTests - the M0 gate.
//
// The required test is "EngineInitialize() returns success". We test that, plus the
// handful of boundary properties that are trivially cheap NOW and become expensive to
// retrofit once code depends on them:
//
//   - the version handshake
//   - failure paths return status codes (never throw, never crash)
//   - stale/double handle use is DETECTED, not acted upon
//   - the ABI struct layout is pinned
//
// No parser. No business logic. We are validating the architecture, not features.
//==============================================================================

#include "candoit_abi.h"
#include "test_harness.h"

#include <cstdlib>
#include <cstring>
#include <string>

// M2A suite (test_m2a.cpp)
void run_m2a_tests();

// M2B suite (test_m2b.cpp)
void run_m2b_tests();

// M3 suite (test_m3_layout.cpp)
void run_m3_layout_tests();
void run_m3_dwarf_tests();  // live GCC/DWARF cross-check
void run_m3_bench_tests();  // opt-in perf benchmark (CDI_BENCH)
void run_m4_lexer_tests();  // frontend lexer + SAS_ECU corpus sweep
void run_m4_preproc_tests();// frontend preprocessor + SAS_ECU corpus sweep
void run_m4_parser_tests(); // frontend parser + SAS_ECU corpus sweep
void run_m4_decl_span_tests(); // declaration spans cover the whole declaration (WI-41)
void run_m5_semantic_tests();// semantic analysis + SAS_ECU corpus sweep
void run_m6_analysis_tests();// program analysis + SAS_ECU corpus sweep
void run_m7_generation_tests();// harness generation + compile validation
void run_m7_5_execution_tests();// harness EXECUTION validation (host cl.exe)
void run_m8_strategy_tests(); // test strategy engine + SAS_ECU corpus sweep
void run_m9_testgen_tests();  // executable test generation + host run
void run_m10_testmodel_tests();// canonical TestCase model + persistence + backend
void run_m11_oracle_tests();   // oracle & verification engine
void run_m13_coverage_tests(); // source coverage instrumentation
void run_m14_expansion_tests();// intelligent test expansion (PRIMARY)
void run_m15_selection_tests();// verification-aware test selection & minimization
void run_m16_reporting_tests();// requirements import, traceability & certification reporting
void run_m17_execution_tests();// execution platform: manager, capabilities, multi-backend
void run_m18_abi_tests();      // M18A public engine facade (ABI): info/profiles/backends/project
void run_em1_tests();          // EM1: Environment Model infrastructure (create/add/serialize)
void run_em2a_tests();         // EM2a: constructor knowledge layer (index/roles/families/lifecycle)
void run_em2b_tests();         // EM2b: ConstructorResolver (report-only object resolution)
void run_ek1_tests();          // EK1: KnowledgeExtractor (derive index from signatures/typedefs)
void run_fb1_tests();          // FB1: FixtureBuilder (EnvironmentModel -> generated fixtures)
void run_rdl1_tests();         // RDL1: DependencyClosureBuilder (exported facts -> link closure)
void run_rdl2_tests();         // RDL2: LinkagePolicy (real vs stubbed TUs; closure policy = dry-run)
void run_p0_tests();           // P0 Stage 2: TestEnvironment in-memory domain model
void run_p0_persistence_tests(); // P0 Stage 3: TestEnvironment serialize/deserialize
void run_p0_lifecycle_tests();   // P0 Stage 4: EnvironmentSession lifecycle
void run_p0_validation_tests();  // P0 Stage 5: TestEnvironment validation
void run_p1_preserve_tests();    // P1 Stage 0: preserve-unknown persistence infrastructure
void run_p1_roles_tests();       // P1 Stage 1: Unit Roles
void run_p1_stub_tests();        // P1 Stage 2: Stub Decisions
void run_p1_facts_tests();       // P1 Stage 3: DependencyFacts DTO
void run_p1_view_tests();        // P1 Stage 4: Dependency View
void run_p1_tier2_tests();       // P1 Stage 5: Tier-2 fact-aware validation
void run_p1_adapter_tests();     // P1 Stage 6: Analysis Adapter (engine facts -> product DTO)
void run_p2_compiler_tests();    // P2 Stage A: CompilerConfiguration
void run_p2_coverage_tests();    // P2 Stage B: CoverageConfiguration
void run_p3_orchestrator_tests(); // P3 Stage 1: Build Orchestrator skeleton (profile resolution)
void run_p3_s2_tests();           // P3 Stage 2 S2.0: Build Orchestrator contracts (DTOs + interfaces)
void run_p3_s2_foundation_tests();// P3 Stage 2 S2.1+S2.2: association, RenderRequest, two-axis signature
void run_p3_s2_harness_build_tests();// P3 Stage 2 S2.3: HeaderBundle, render, compile, BuildArtifact
void run_p3_s2_execution_tests();  // P3 Stage 2 S2.4+S2.5: build cache + identity dispatch
void run_p3_s2_facade_tests();     // P3 Stage 2 S2.6: Build/Run facade + multi-UUT aggregation
void run_m1_public_api_tests();    // Stage 3 M1: Public Build/Run API (BuildSession)
void run_m2_history_tests();       // Stage 3 M2: Test Run History (HistoryStore)
void run_m3_cbt_tests();           // Stage 3 M3: Change-Based Testing (Selection)
void run_m4_coordinator_tests();   // Stage 3 M4: Multi-environment orchestration (Coordinator)
void run_m5_smartstubs_tests();    // Wave B M5: Rich SmartStubs (ADR-030)
void run_m6_datadriven_tests();    // Wave B M6: Data-Driven Harness + two-axis completion

namespace {

//------------------------------------------------------------------------------
// THE REQUIRED M0 TEST
//------------------------------------------------------------------------------
void test_engine_initialize_returns_success() {
    TEST("cdi_engine_initialize returns success");

    cdi_engine_config cfg{};                    // zero-init: never leave padding dirty
    cfg.size        = sizeof(cdi_engine_config);
    cfg.abi_version = CDI_ABI_VERSION;

    cdi_engine engine = nullptr;
    const cdi_status rc = cdi_engine_initialize(&cfg, &engine);

    CHECK(rc == CDI_STATUS_OK);
    REQUIRE(engine != nullptr);                 // pointless to continue without a handle

    CHECK(cdi_engine_shutdown(engine) == CDI_STATUS_OK);
}

//------------------------------------------------------------------------------
// Version handshake
//------------------------------------------------------------------------------
void test_abi_version() {
    TEST("cdi_get_abi_version reports the compiled-in version");

    const uint32_t v = cdi_get_abi_version();
    CHECK(CDI_ABI_VERSION_MAJOR_OF(v) == CDI_ABI_VERSION_MAJOR);
    CHECK(CDI_ABI_VERSION_MINOR_OF(v) == CDI_ABI_VERSION_MINOR);
}

// A NULL config must be accepted (defaults), because C# will often pass nothing.
void test_null_config_uses_defaults() {
    TEST("cdi_engine_initialize(NULL config) uses defaults");

    cdi_engine engine = nullptr;
    CHECK(cdi_engine_initialize(nullptr, &engine) == CDI_STATUS_OK);
    REQUIRE(engine != nullptr);
    CHECK(cdi_engine_shutdown(engine) == CDI_STATUS_OK);
}

//------------------------------------------------------------------------------
// Failure paths.
//
// These matter more than they look. Every one of them is a case where a naive
// implementation CRASHES the host process instead of returning a code - and a crash
// inside a P/Invoke takes the whole WinForms app down with no stack trace worth having.
//------------------------------------------------------------------------------
void test_null_out_param_is_rejected() {
    TEST("cdi_engine_initialize(out=NULL) is rejected, not crashed");
    CHECK(cdi_engine_initialize(nullptr, nullptr) == CDI_STATUS_INVALID_ARGUMENT);
}

void test_major_version_mismatch_is_refused() {
    TEST("a MAJOR ABI mismatch is refused, never 'tried anyway'");

    cdi_engine_config cfg{};
    cfg.size        = sizeof(cdi_engine_config);
    cfg.abi_version = CDI_ABI_VERSION_PACK(CDI_ABI_VERSION_MAJOR + 1, 0);

    cdi_engine engine = nullptr;
    CHECK(cdi_engine_initialize(&cfg, &engine) == CDI_STATUS_ABI_VERSION_MISMATCH);
    CHECK(engine == nullptr);   // never leave a garbage pointer on a failure path
}

void test_shutdown_null_is_a_noop() {
    TEST("cdi_engine_shutdown(NULL) is a no-op, not an error");
    // C#'s SafeHandle releases unconditionally; it must not have to special-case null.
    CHECK(cdi_engine_shutdown(nullptr) == CDI_STATUS_OK);
}

void test_double_shutdown_is_detected() {
    TEST("double shutdown is DETECTED, not acted upon");

    cdi_engine engine = nullptr;
    REQUIRE(cdi_engine_initialize(nullptr, &engine) == CDI_STATUS_OK);
    REQUIRE(engine != nullptr);

    CHECK(cdi_engine_shutdown(engine) == CDI_STATUS_OK);

    // The magic value was poisoned on the first shutdown. Without it, this second call
    // would free memory we no longer own - turning a caller bug into heap corruption
    // that surfaces somewhere else entirely, much later. With it, we simply say no.
    CHECK(cdi_engine_shutdown(engine) == CDI_STATUS_INVALID_HANDLE);
}

void test_status_message_is_never_null() {
    TEST("cdi_status_message never returns NULL");
    CHECK(cdi_status_message(CDI_STATUS_OK) != nullptr);
    CHECK(cdi_status_message(CDI_STATUS_INVALID_HANDLE) != nullptr);
    CHECK(cdi_status_message(static_cast<cdi_status>(9999)) != nullptr);  // unknown code
}

//------------------------------------------------------------------------------
// ABI layout pins.
//
// candoit_abi.h already static_asserts these at COMPILE time - which is the real
// protection. Asserting them again at run time documents the intent and guards against
// the pins ever being weakened or removed.
//------------------------------------------------------------------------------
void test_abi_layout_is_pinned() {
    TEST("ABI struct layout is pinned");
    CHECK(sizeof(cdi_engine_config) == 16);
    CHECK(offsetof(cdi_engine_config, size) == 0);        // size MUST be first, forever
    CHECK(offsetof(cdi_engine_config, abi_version) == 4);
    CHECK(sizeof(cdi_status) == 4);
}

}  // namespace

int main(int argc, char** argv) {
    // Optional suite filter: `NativeTests <substr>` or CDI_TEST_FILTER=<substr> runs only suites
    // whose tag contains <substr> (e.g. "ek1", "em", "m17"). Empty = run everything. This keeps
    // iteration fast (the EM/EK suites run in ms; the full suite's cost is the M17 gcc runs + the
    // SAS_ECU sweeps). The M0 ABI-foundation checks always run - they are instant.
    // `--sas` opts INTO the corpus sweeps (off by default; see test_harness.h). Taken before the
    // filter so it is never mistaken for one.
    std::string filter;
    for (int i = 1; i < argc; ++i) {
        if (!argv[i]) continue;
        if (std::string(argv[i]) == "--sas") { cdi::test::enable_corpus(); continue; }
        if (filter.empty()) filter = argv[i];
    }
    // Env var is a FALLBACK, never an override: an explicit command-line filter wins.
    if (filter.empty())
        if (const char* e = std::getenv("CDI_TEST_FILTER")) filter = e;
    auto want = [&](const char* tag) {
        return filter.empty() || std::string(tag).find(filter) != std::string::npos;
    };

    std::printf("CanDoIt NativeTests - M0 (foundation)%s%s\n\n",
                filter.empty() ? "" : "  filter=", filter.c_str());

    test_engine_initialize_returns_success();   // the required M0 test
    test_abi_version();
    test_null_config_uses_defaults();
    test_null_out_param_is_rejected();
    test_major_version_mismatch_is_refused();
    test_shutdown_null_is_a_noop();
    test_double_shutdown_is_detected();
    test_status_message_is_never_null();
    test_abi_layout_is_pinned();

    if (want("m2a")) run_m2a_tests();
    if (want("m2b")) run_m2b_tests();
    if (want("m3"))  { run_m3_layout_tests(); run_m3_dwarf_tests(); run_m3_bench_tests(); }
    if (want("m4"))  { run_m4_lexer_tests(); run_m4_preproc_tests(); run_m4_parser_tests();
                       run_m4_decl_span_tests(); }
    if (want("m5"))  run_m5_semantic_tests();
    if (want("m6"))  run_m6_analysis_tests();
    if (want("m7"))  { run_m7_generation_tests(); run_m7_5_execution_tests(); }
    if (want("m8"))  run_m8_strategy_tests();
    if (want("m9"))  run_m9_testgen_tests();
    if (want("m10")) run_m10_testmodel_tests();
    if (want("m11")) run_m11_oracle_tests();
    if (want("m13")) run_m13_coverage_tests();
    if (want("m14")) run_m14_expansion_tests();
    if (want("m15")) run_m15_selection_tests();
    if (want("m16")) run_m16_reporting_tests();
    if (want("m17")) run_m17_execution_tests();
    if (want("m18")) run_m18_abi_tests();
    if (want("em1")) run_em1_tests();
    if (want("em2a")) run_em2a_tests();
    if (want("em2b")) run_em2b_tests();
    if (want("ek1")) run_ek1_tests();
    if (want("fb1")) run_fb1_tests();
    if (want("rdl1")) run_rdl1_tests();
    if (want("rdl2")) run_rdl2_tests();
    if (want("p0"))  { run_p0_tests(); run_p0_persistence_tests(); run_p0_lifecycle_tests(); run_p0_validation_tests(); }
    if (want("p1"))  { run_p1_preserve_tests(); run_p1_roles_tests(); run_p1_stub_tests(); run_p1_facts_tests(); run_p1_view_tests(); run_p1_tier2_tests(); run_p1_adapter_tests(); }
    if (want("p2"))  { run_p2_compiler_tests(); run_p2_coverage_tests(); }
    if (want("p3"))  { run_p3_orchestrator_tests(); run_p3_s2_tests(); run_p3_s2_foundation_tests(); run_p3_s2_harness_build_tests(); run_p3_s2_execution_tests(); run_p3_s2_facade_tests(); }
    // Stage 3 / Wave B. NOTE: these use DESCRIPTIVE tags, not "m1".."m5" - those are already taken by the
    // engine milestones above (m3=layout/DWARF, m4=frontend, m5=semantic), and reusing them made a single
    // tag run two unrelated suites.
    if (want("api"))        { run_m1_public_api_tests(); }
    if (want("history"))    { run_m2_history_tests(); }
    if (want("cbt"))        { run_m3_cbt_tests(); }
    if (want("coord"))      { run_m4_coordinator_tests(); }
    if (want("smartstubs")) { run_m5_smartstubs_tests(); }
    if (want("datadriven")) { run_m6_datadriven_tests(); }

    return cdi::test::summary();
}
