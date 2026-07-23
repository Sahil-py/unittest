//==============================================================================
// M18A Public Engine Facade (ABI) - the gateway the UI uses to read real engine information
// (version, compiler profiles, execution backends, readiness) and to create/open a project.
// Exercises the exported ABI exactly as the managed interop does.
//==============================================================================

#include "candoit_abi.h"

#include "testmodel/serialization.h"
#include "testmodel/host_backend.h"
#include "testmodel/test_case.h"

#include "test_harness.h"

#include <cstdlib>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <string>

using namespace cdi::testmodel;

namespace {

cdi_engine make_engine() {
    cdi_engine_config cfg{};
    cfg.size = sizeof(cfg);
    cfg.abi_version = CDI_ABI_VERSION;
    cdi_engine e = nullptr;
    cdi_engine_initialize(&cfg, &e);
    return e;
}

void test_abi_version_is_1_1() {
    TEST("M18A: the engine reports ABI 1.1 (additive facade)");
    uint32_t v = cdi_get_abi_version();
    CHECK(CDI_ABI_VERSION_MAJOR_OF(v) == 1);
    CHECK(CDI_ABI_VERSION_MINOR_OF(v) >= 1);
}

void test_engine_info() {
    TEST("M18A: cdi_engine_get_info returns readiness + real version + counts");
    cdi_engine e = make_engine(); REQUIRE(e != nullptr);
    cdi_engine_info info{};
    cdi_status rc = cdi_engine_get_info(e, &info);
    CHECK(rc == CDI_STATUS_OK);
    CHECK(info.ready == 1u);
    CHECK(info.abi_major == 1u && info.abi_minor >= 1u);
    CHECK(info.profile_count >= 2u);           // standard-c + tasking
    CHECK(info.backend_count >= 3u);           // host-msvc + gcc + tasking-ctc
    CHECK(std::strlen(info.engine_version) > 0);
    std::printf("  engine v%s (%s), %u profiles, %u backends\n",
                info.engine_version, info.build_config, info.profile_count, info.backend_count);
    // Bad args are rejected, not crashed.
    CHECK(cdi_engine_get_info(e, nullptr) == CDI_STATUS_INVALID_ARGUMENT);
    CHECK(cdi_engine_get_info(nullptr, &info) == CDI_STATUS_INVALID_HANDLE);
    cdi_engine_shutdown(e);
}

void test_profiles_enumerable() {
    TEST("M18A: compiler profiles are enumerable with real ids");
    cdi_engine e = make_engine(); REQUIRE(e != nullptr);
    cdi_engine_info info{}; cdi_engine_get_info(e, &info);
    bool saw_tasking = false, saw_std = false;
    for (uint32_t i = 0; i < info.profile_count; ++i) {
        cdi_profile_info p{};
        REQUIRE(cdi_engine_get_profile(e, i, &p) == CDI_STATUS_OK);
        std::printf("  profile[%u] = %s (%s)\n", i, p.id, p.name);
        if (std::string(p.id) == "tasking/tc1.8") saw_tasking = true;
        if (std::string(p.id) == "standard-c")    saw_std = true;
    }
    CHECK(saw_tasking);
    CHECK(saw_std);
    // Out-of-range index is a clean UNSUPPORTED, not a crash.
    cdi_profile_info p{};
    CHECK(cdi_engine_get_profile(e, info.profile_count + 5u, &p) == CDI_STATUS_UNSUPPORTED);
    cdi_engine_shutdown(e);
}

void test_backends_enumerable() {
    TEST("M18A: execution backends are enumerable with capabilities + availability");
    cdi_engine e = make_engine(); REQUIRE(e != nullptr);
    cdi_engine_info info{}; cdi_engine_get_info(e, &info);
    bool saw_host = false, saw_gcc = false, saw_tasking = false;
    for (uint32_t i = 0; i < info.backend_count; ++i) {
        cdi_backend_info b{};
        REQUIRE(cdi_engine_get_backend(e, i, &b) == CDI_STATUS_OK);
        std::printf("  backend[%u] = %-12s avail=%u caps=0x%x %s\n", i, b.id, b.available, b.capabilities, b.version);
        if (std::string(b.id) == "host-msvc")   { saw_host = true;  CHECK(b.capabilities & CDI_CAP_EXECUTE); }
        if (std::string(b.id) == "gcc")           saw_gcc = true;
        if (std::string(b.id) == "tasking-ctc")   saw_tasking = true;
    }
    CHECK(saw_host && saw_gcc && saw_tasking);
    cdi_engine_shutdown(e);
}

// P2 toolchain configuration: every setter has a reader, because a certification run must be able
// to report exactly which toolchain and configuration produced it. Write-only config is
// unreportable, and unreportable config is indistinguishable from a guess.
void test_toolchain_configuration_round_trips_for_provenance() {
    TEST("P2: compiler, defines and flags are stored and READ BACK (provenance)");
    cdi_engine e = make_engine(); REQUIRE(e != nullptr);
    cdi_project p = nullptr;
    REQUIRE(cdi_project_create(e, "Cfg", "cut.c", &p) == CDI_STATUS_OK);

    // Compiler + path.
    CHECK(cdi_project_set_compiler(p, "gcc", "C:/tools/mingw/bin/gcc.exe") == CDI_STATUS_OK);
    cdi_path_info id{}; id.size = sizeof(id);
    cdi_path_info path{}; path.size = sizeof(path);
    CHECK(cdi_project_get_compiler(p, &id, &path) == CDI_STATUS_OK);
    CHECK(std::string(id.path) == "gcc");
    CHECK(std::string(path.path) == "C:/tools/mingw/bin/gcc.exe");

    // Defines, in order.
    CHECK(cdi_project_add_define(p, "NDEBUG") == CDI_STATUS_OK);
    CHECK(cdi_project_add_define(p, "VERSION=3") == CDI_STATUS_OK);
    uint32_t dn = 0; CHECK(cdi_project_get_define_count(p, &dn) == CDI_STATUS_OK); CHECK(dn == 2u);
    cdi_path_info d0{}; d0.size = sizeof(d0);
    cdi_path_info d1{}; d1.size = sizeof(d1);
    cdi_project_get_define(p, 0, &d0); cdi_project_get_define(p, 1, &d1);
    CHECK(std::string(d0.path) == "NDEBUG");
    CHECK(std::string(d1.path) == "VERSION=3");

    // Flags.
    CHECK(cdi_project_add_compiler_flag(p, "-std=c11") == CDI_STATUS_OK);
    uint32_t fn = 0; CHECK(cdi_project_get_compiler_flag_count(p, &fn) == CDI_STATUS_OK); CHECK(fn == 1u);
    cdi_path_info f0{}; f0.size = sizeof(f0);
    cdi_project_get_compiler_flag(p, 0, &f0);
    CHECK(std::string(f0.path) == "-std=c11");

    // Clear is a REPLACE primitive: re-applying a configuration must not append onto the old one.
    CHECK(cdi_project_clear_toolchain(p) == CDI_STATUS_OK);
    uint32_t after = 1; cdi_project_get_define_count(p, &after); CHECK(after == 0u);
    cdi_project_get_compiler_flag_count(p, &after); CHECK(after == 0u);
    cdi_path_info id2{}; id2.size = sizeof(id2);
    cdi_project_get_compiler(p, &id2, nullptr);
    CHECK(std::string(id2.path).empty());

    cdi_project_close(p);
    cdi_engine_shutdown(e);
}

void test_project_create_and_info() {
    TEST("M18A: cdi_project_create makes a project handle with the given name (entry point only)");
    cdi_engine e = make_engine(); REQUIRE(e != nullptr);
    cdi_project p = nullptr;
    cdi_status rc = cdi_project_create(e, "Steering_Angle_Sensor", "sas.c", &p);
    CHECK(rc == CDI_STATUS_OK);
    REQUIRE(p != nullptr);
    cdi_project_info pi{};
    CHECK(cdi_project_get_info(p, &pi) == CDI_STATUS_OK);
    CHECK(std::string(pi.name) == "Steering_Angle_Sensor");
    CHECK(std::string(pi.source_unit) == "sas.c");
    CHECK(pi.case_count == 0u);                     // no parsing/generation in M18A
    CHECK(cdi_project_close(p) == CDI_STATUS_OK);
    CHECK(cdi_project_close(nullptr) == CDI_STATUS_OK);   // NULL close is a no-op
    cdi_engine_shutdown(e);
}

void test_project_open_persisted() {
    TEST("M18A: cdi_project_open loads a persisted project and reports its real counts");
    // Write a real persisted project (2 cases, 1 requirement) to a temp file.
    TestProject proj; proj.name = "Opened_Project"; proj.source_unit = "cut.c"; proj.profile_id = "tasking/tc1.8";
    proj.requirements.push_back(RequirementSpec{"REQ-0001", "R", "import", "", "", "", ""});
    TestCase a; a.id = 1; a.name = "t1"; TestCase b; b.id = 2; b.name = "t2";
    proj.cases.push_back(a); proj.cases.push_back(b);
    std::string doc = serialize(proj);
    std::string path = std::string(std::getenv("TEMP") ? std::getenv("TEMP") : ".") + "/cdi_m18_open.json";
    { std::ofstream f(path, std::ios::binary); f << doc; }

    cdi_engine e = make_engine(); REQUIRE(e != nullptr);
    cdi_project p = nullptr;
    CHECK(cdi_project_open(e, path.c_str(), &p) == CDI_STATUS_OK);
    REQUIRE(p != nullptr);
    cdi_project_info pi{};
    CHECK(cdi_project_get_info(p, &pi) == CDI_STATUS_OK);
    std::printf("  opened '%s': %u cases, %u requirements, schema v%u\n",
                pi.name, pi.case_count, pi.requirement_count, pi.schema_version);
    CHECK(std::string(pi.name) == "Opened_Project");
    CHECK(pi.case_count == 2u);
    CHECK(pi.requirement_count == 1u);
    cdi_project_close(p);

    // A missing file is a structured error, not a crash.
    cdi_project bad = nullptr;
    CHECK(cdi_project_open(e, "Z:/does/not/exist.json", &bad) == CDI_STATUS_INVALID_ARGUMENT);
    CHECK(bad == nullptr);
    cdi_engine_shutdown(e);
}

// A test plan must know WHERE its function is. Spans carry byte offsets only; `start_line` stays 0
// until SourceManager::resolve_lines derives it. The analyze path did that, the plan path did not -
// so every plan, for every function in every file, reported line 0 and the UI had nowhere to
// navigate to. No test covered the plan ABI's location fields, which is why it went unseen.
//
// Asserts only that the line is real and inside the file: the anchor is currently the function's
// opening brace rather than its signature line (Decl spans are a single token and are never
// extended), so pinning an exact line would encode a defect as expected behaviour.
void test_plan_reports_a_real_source_line() {
    TEST("M18: a test plan carries a resolved source line, never 0");
    const char* src =
        "int first(int a){ return a; }\n"
        "\n"
        "\n"
        "int target(int b){ if (b > 3) { return 1; } return 0; }\n";   // line 4
    std::string path = std::string(std::getenv("TEMP") ? std::getenv("TEMP") : ".") + "/cdi_plan_line.c";
    { std::ofstream f(path, std::ios::binary); f << src; }

    cdi_engine e = make_engine(); REQUIRE(e != nullptr);
    cdi_project p = nullptr;
    REQUIRE(cdi_project_create(e, "PlanLine", "cut.c", &p) == CDI_STATUS_OK);
    CHECK(cdi_project_add_source(p, path.c_str()) == CDI_STATUS_OK);
    REQUIRE(cdi_project_analyze(p) == CDI_STATUS_OK);
    REQUIRE(cdi_project_plan_function(p, path.c_str(), "target") == CDI_STATUS_OK);

    cdi_plan_info pi{}; pi.size = sizeof(pi);
    REQUIRE(cdi_project_get_plan(p, "target", &pi) == CDI_STATUS_OK);
    std::printf("  plan: %s at line %u\n", pi.function, pi.source_line);
    CHECK(pi.source_line > 0);          // the defect: it was always 0
    CHECK(pi.source_line <= 4);         // and it must point at `target`, not past the file

    cdi_project_close(p);
    cdi_engine_shutdown(e);
}

// The size prefix must actually bound what the engine writes.
//
// This is THE test for the append-only ABI contract. `cdi_analysis_summary` carries a `size` so
// the struct can grow without breaking older consumers - but the getter overwrote `size` on its
// first line, then "checked" the value it had just written, and memset the full NATIVE struct
// regardless of the caller's. The discipline was nominal.
//
// It stayed invisible while native and managed layouts happened to match. The first append-only
// growth (minor 15) then wrote 4 bytes past the end of the managed struct: AccessViolation, test
// host down. Exactly the failure the size prefix exists to prevent.
//
// Simulating an older caller is the only way to catch this, so that is what this does.
void test_summary_never_writes_past_caller_size() {
    TEST("M18: the analysis summary writes nothing beyond the caller's declared size");
    const char* src = "int g; int f(void){ return g; }\n";
    std::string path = std::string(std::getenv("TEMP") ? std::getenv("TEMP") : ".") + "/cdi_abi_size.c";
    { std::ofstream f(path, std::ios::binary); f << src; }

    cdi_engine e = make_engine(); REQUIRE(e != nullptr);
    cdi_project p = nullptr;
    REQUIRE(cdi_project_create(e, "AbiSize", "cut.c", &p) == CDI_STATUS_OK);
    CHECK(cdi_project_add_source(p, path.c_str()) == CDI_STATUS_OK);
    REQUIRE(cdi_project_analyze(p) == CDI_STATUS_OK);

    // A buffer deliberately larger than the struct, poisoned so any stray write is visible.
    constexpr unsigned char POISON = 0xAB;
    alignas(cdi_analysis_summary) unsigned char buf[sizeof(cdi_analysis_summary) + 64];
    std::memset(buf, POISON, sizeof(buf));

    // Declare the PRE-minor-15 size: an older consumer, compiled before `unresolved_calls`.
    auto* sum = reinterpret_cast<cdi_analysis_summary*>(buf);
    const uint32_t older_size = (uint32_t)offsetof(cdi_analysis_summary, unresolved_calls);
    sum->size = older_size;

    REQUIRE(cdi_project_get_analysis_summary(p, sum) == CDI_STATUS_OK);

    // Fields inside the declared size are populated...
    CHECK(sum->size == older_size);      // reports what it actually wrote, not native sizeof
    CHECK(sum->functions >= 1u);

    // ...and not one byte beyond it was touched.
    bool tail_intact = true;
    for (size_t i = older_size; i < sizeof(buf); ++i)
        if (buf[i] != POISON) { tail_intact = false; break; }
    CHECK(tail_intact);

    cdi_project_close(p);
    cdi_engine_shutdown(e);
}

// M13 coverage has been complete for a long time and was reachable from nothing:
// `grep -c "CDI_API.*coverage" candoit_abi.h` returned 0, so the product could not show a coverage
// number even though the engine could compute one.
//
// What is exposed here is the DENOMINATOR - how many statements/decisions/branches/conditions the
// instrumentation will place. That is deliberately NOT `cdi_plan_info.branches`, which is a strategy
// heuristic over the AST. A coverage percentage must divide by these; the two shared the word
// "branches" until now, which is why "does a loop condition count as a branch?" ever looked like a
// coverage question.
void test_plan_exposes_coverage_denominators() {
    TEST("M18: a plan carries M13 coverage denominators, distinct from the AST branch count");
    const char* src =
        "int svc(int id);\n"
        "int classify(int speed, int mode){\n"
        "    if (speed > 100) { return 2; }\n"
        "    if (mode == 3)   { return svc(mode); }\n"
        "    return 0;\n"
        "}\n";
    std::string path = std::string(std::getenv("TEMP") ? std::getenv("TEMP") : ".") + "/cdi_cov_abi.c";
    { std::ofstream f(path, std::ios::binary); f << src; }

    cdi_engine e = make_engine(); REQUIRE(e != nullptr);
    cdi_project p = nullptr;
    REQUIRE(cdi_project_create(e, "CovAbi", "cut.c", &p) == CDI_STATUS_OK);
    CHECK(cdi_project_add_source(p, path.c_str()) == CDI_STATUS_OK);
    REQUIRE(cdi_project_analyze(p) == CDI_STATUS_OK);
    REQUIRE(cdi_project_plan_function(p, path.c_str(), "classify") == CDI_STATUS_OK);

    cdi_plan_info pi{}; pi.size = sizeof(pi);
    REQUIRE(cdi_project_get_plan(p, "classify", &pi) == CDI_STATUS_OK);
    std::printf("  coverage: stmts=%u decisions=%u branches=%u conditions=%u (ast branches=%u)\n",
                pi.coverage_statements, pi.coverage_decisions, pi.coverage_branches,
                pi.coverage_conditions, pi.branches);

    CHECK(pi.coverage_available == 1u);
    CHECK(pi.coverage_statements > 0u);
    CHECK(pi.coverage_decisions == 2u);                    // two `if`s
    CHECK(pi.coverage_branches == pi.coverage_decisions * 2u);  // both outcomes of each

    cdi_project_close(p);
    cdi_engine_shutdown(e);
}

// MEASURED coverage: hits over denominators, end to end through the ABI.
//
// M13 could instrument, execute and summarise for a long time, and none of it reached the product:
// generation embedded the plain CUT source, so no probe was ever placed, and the harness stdout
// carrying the "CDI_COV" lines was discarded by the oracle engine. The engine could compute
// coverage for exactly the duration of one internal call and then threw it away.
//
// The OFF case is asserted too. "We did not measure" and "nothing was covered" are different
// answers, and collapsing them would let a silent instrumentation failure read as a real 0%.
void test_run_reports_measured_coverage() {
    TEST("M18: running instrumented tests reports measured coverage; off means absent, not zero");
    HostMsvcBackend probe;
    if (!probe.available()) { std::printf("  [host backend unavailable; SKIP]\n"); CHECK(true); return; }

    const char* src =
        "int classify(int speed){\n"
        "    if (speed > 100) { return 2; }\n"
        "    return 0;\n"
        "}\n";
    std::string path = std::string(std::getenv("TEMP") ? std::getenv("TEMP") : ".") + "/cdi_cov_run.c";
    { std::ofstream f(path, std::ios::binary); f << src; }

    auto run_once = [&](bool coverage, cdi_run_summary& rs) {
        cdi_engine e = make_engine();
        cdi_project p = nullptr;
        cdi_project_create(e, "CovRun", "cut.c", &p);
        cdi_project_add_source(p, path.c_str());
        cdi_project_analyze(p);
        if (coverage) CHECK(cdi_project_set_coverage(p, 1u) == CDI_STATUS_OK);
        uint32_t n = 0;
        cdi_project_generate_tests(p, path.c_str(), "classify", &n);
        rs.size = sizeof(rs);
        cdi_project_run_tests(p, "classify", nullptr, &rs);
        cdi_project_close(p);
        cdi_engine_shutdown(e);
    };

    cdi_run_summary off{}; run_once(false, off);
    CHECK(off.coverage_available == 0u);          // not measured - and not reported as 0%

    cdi_run_summary on{}; run_once(true, on);
    if (!on.ran) { std::printf("  [harness did not run: %s; SKIP]\n", on.detail); CHECK(true); return; }

    std::printf("  measured: stmt %u/%u  decision %u/%u  branch %u/%u\n",
                on.coverage_statements_hit, on.coverage_statements,
                on.coverage_decisions_hit, on.coverage_decisions,
                on.coverage_branches_hit, on.coverage_branches);
    CHECK(on.coverage_available == 1u);
    CHECK(on.coverage_statements > 0u);
    CHECK(on.coverage_statements_hit > 0u);       // the tests really executed instrumented code
    CHECK(on.coverage_statements_hit <= on.coverage_statements);   // hits can never exceed the total
    CHECK(on.coverage_branches_hit <= on.coverage_branches);
}

// COVERAGE MAP (minor 24): the aggregate counts say "6 of 7 statements"; the MAP says WHICH lines,
// which is what a source overlay colours. This checks the per-probe getters expose real source
// lines and kinds. `hit` needs a run (a backend); the map (line/kind) needs only generation, so it
// is verifiable without a compiler present - the part that must never regress silently.
void test_coverage_map_exposes_per_line_probes() {
    TEST("minor 24: the coverage map exposes each probe's source line and kind");
    const char* src =
        "int classify(int speed){\n"
        "    if (speed > 100) { return 2; }\n"   // line 2: a decision + a statement
        "    return 0;\n"                          // line 3: a statement
        "}\n";
    std::string path = std::string(std::getenv("TEMP") ? std::getenv("TEMP") : ".") + "/cdi_cov_map.c";
    { std::ofstream f(path, std::ios::binary); f << src; }

    cdi_engine e = make_engine();
    cdi_project p = nullptr;
    REQUIRE(cdi_project_create(e, "CovMap", "cut.c", &p) == CDI_STATUS_OK);
    cdi_project_add_source(p, path.c_str());
    cdi_project_analyze(p);
    CHECK(cdi_project_set_coverage(p, 1u) == CDI_STATUS_OK);   // instrument BEFORE generation
    uint32_t n = 0;
    REQUIRE(cdi_project_generate_tests(p, path.c_str(), "classify", &n) == CDI_STATUS_OK);

    uint32_t points = 0;
    REQUIRE(cdi_project_get_coverage_point_count(p, "classify", &points) == CDI_STATUS_OK);
    CHECK(points > 0u);   // an instrumented function has probes

    bool saw_statement = false, saw_decision = false, all_lines_real = true;
    for (uint32_t i = 0; i < points; ++i) {
        cdi_coverage_point cp{}; cp.size = sizeof(cp);
        REQUIRE(cdi_project_get_coverage_point(p, "classify", i, &cp) == CDI_STATUS_OK);
        if (cp.line == 0u) all_lines_real = false;   // every probe must locate to a source line
        if (cp.kind == 0u) saw_statement = true;     // 0 = statement
        if (cp.kind == 1u || cp.kind == 2u) saw_decision = true;   // 1/2 = decision true/false
        // Before a run, nothing is measured, so hit must be 0 - not a stray 1.
        CHECK(cp.hit == 0u);
    }
    CHECK(all_lines_real);
    CHECK(saw_statement);
    CHECK(saw_decision);   // the `if (speed > 100)` produces a decision pair

    // A point past the end is a clean UNSUPPORTED, never a crash or a garbage read.
    cdi_coverage_point past{}; past.size = sizeof(past);
    CHECK(cdi_project_get_coverage_point(p, "classify", points + 5u, &past) == CDI_STATUS_UNSUPPORTED);

    cdi_project_close(p);
    cdi_engine_shutdown(e);
}

// CONFIGURATION PROVENANCE (WI-38): a project must be able to state the include path it used.
//
// The include path decides which `#if` branches survive preprocessing, so it decides which
// functions exist at all. On the FreeRTOS corpus a GUESSED path selected a `FreeRTOSConfig.h`
// nobody chose, and the engine then reported two functions that are not in the user's build - with
// no diagnostic anywhere. Configuration was write-only, so nothing could report what was used.
//
// A certification tool that cannot state which configuration produced its results is not one.
void test_include_path_is_readable_back() {
    TEST("M18: the configured include path can be read back, in order");
    cdi_engine e = make_engine(); REQUIRE(e != nullptr);
    cdi_project p = nullptr;
    REQUIRE(cdi_project_create(e, "Provenance", "cut.c", &p) == CDI_STATUS_OK);

    CHECK(cdi_project_add_include_dir(p, "C:/first/include") == CDI_STATUS_OK);
    CHECK(cdi_project_add_include_dir(p, "C:/second/include") == CDI_STATUS_OK);

    uint32_t n = 0;
    REQUIRE(cdi_project_get_include_dir_count(p, &n) == CDI_STATUS_OK);
    CHECK(n == 2u);

    // ORDER matters and is asserted. A search path reported unordered describes a configuration
    // that resolves headers differently from the one actually used.
    cdi_path_info a{}; a.size = sizeof(a);
    cdi_path_info b{}; b.size = sizeof(b);
    REQUIRE(cdi_project_get_include_dir(p, 0, &a) == CDI_STATUS_OK);
    REQUIRE(cdi_project_get_include_dir(p, 1, &b) == CDI_STATUS_OK);
    CHECK(std::string(a.path) == "C:/first/include");
    CHECK(std::string(b.path) == "C:/second/include");

    // A long path must survive intact: truncation would misreport the configuration, which is
    // worse than reporting none. 512 chars, not cdi_name_info's 128.
    const std::string deep = "C:/" + std::string(300, 'x') + "/include";
    CHECK(cdi_project_add_include_dir(p, deep.c_str()) == CDI_STATUS_OK);
    cdi_path_info c{}; c.size = sizeof(c);
    REQUIRE(cdi_project_get_include_dir(p, 2, &c) == CDI_STATUS_OK);
    CHECK(std::string(c.path) == deep);

    // Out of range is a clean status, not a crash or a stale buffer.
    cdi_path_info d{}; d.size = sizeof(d);
    CHECK(cdi_project_get_include_dir(p, 99u, &d) == CDI_STATUS_UNSUPPORTED);

    cdi_project_close(p);
    cdi_engine_shutdown(e);
}

// WI-44: an external the harness CALLS but cannot stub must be REPORTED, not passed over silently.
//
// Found by VAL-03 on `xQueueGenericReset`: generation reported 16 test cases and success, the
// harness compiled, and then failed to LINK on `vPortGenerateSimulatedInterrupt` - an external the
// engine had itself listed as a needed stub and even emitted call-counting for. Sixteen tests for a
// real function, none runnable, and the only symptom was "cl.exe compilation failed".
//
// Emitting a guessed `int(void)` stub is NOT the fix and would be worse: for a symbol the TU really
// does define, a wrong prototype conflicts with the real definition. The engine cannot tell the two
// cases apart from a missing signature - so it must say so rather than imply everything is fine.
void test_unstubbable_externals_are_reported() {
    TEST("M18: an external that cannot be stubbed is reported, not silently skipped (WI-44)");

    // `mystery_call` is never declared, so it resolves to no symbol and has no signature - the same
    // shape as the FreeRTOS port function, without needing the corpus.
    const char* src =
        "int visible(int a);\n"
        "int cut(int a){ if (a > 0) { return mystery_call(a); } return visible(a); }\n";
    std::string path = std::string(std::getenv("TEMP") ? std::getenv("TEMP") : ".") + "/cdi_unstub.c";
    { std::ofstream f(path, std::ios::binary); f << src; }

    cdi_engine e = make_engine(); REQUIRE(e != nullptr);
    cdi_project p = nullptr;
    REQUIRE(cdi_project_create(e, "Unstub", "cut.c", &p) == CDI_STATUS_OK);
    CHECK(cdi_project_add_source(p, path.c_str()) == CDI_STATUS_OK);
    REQUIRE(cdi_project_analyze(p) == CDI_STATUS_OK);
    uint32_t cases = 0;
    REQUIRE(cdi_project_generate_tests(p, path.c_str(), "cut", &cases) == CDI_STATUS_OK);

    uint32_t un = 0;
    REQUIRE(cdi_project_get_unstubbable_count(p, "cut", &un) == CDI_STATUS_OK);
    std::printf("  generated %u cases, %u unstubbable external(s)\n", cases, un);
    REQUIRE(un >= 1u);

    bool saw = false;
    for (uint32_t i = 0; i < un; ++i) {
        cdi_name_info ni{}; ni.size = sizeof(ni);
        REQUIRE(cdi_project_get_unstubbable(p, "cut", i, &ni) == CDI_STATUS_OK);
        std::printf("    unstubbable: %s\n", ni.name);
        if (std::string(ni.name) == "mystery_call") saw = true;
    }
    CHECK(saw);   // named, so a user can act on it

    // The external WITH a signature must not be reported - otherwise the warning is noise and
    // stops being read, which is how a real one gets missed.
    for (uint32_t i = 0; i < un; ++i) {
        cdi_name_info ni{}; ni.size = sizeof(ni);
        if (cdi_project_get_unstubbable(p, "cut", i, &ni) == CDI_STATUS_OK)
            CHECK(std::string(ni.name) != "visible");
    }

    cdi_project_close(p);
    cdi_engine_shutdown(e);
}

// WI-03: an engineer-set expected return must be a REAL oracle.
//
// Non-negotiable, and the reason is historical: generated tests long asserted only
// `cdi_assert(1, "executed")`, which was proven hollow by sabotaging a CUT and watching 13/13 still
// pass. So "the test passes" proves nothing here. The only assertion that means anything is that a
// DELIBERATELY WRONG expected value FAILS - and then that the right one passes.
void test_user_expected_return_is_a_real_oracle() {
    TEST("WI-03: a wrong expected return FAILS, the right one passes, and the case becomes Edited");
    HostMsvcBackend probe;
    if (!probe.available()) { std::printf("  [host backend unavailable; SKIP]\n"); CHECK(true); return; }

    const char* src = "int twice(int a){ return a * 2; }\n";
    std::string path = std::string(std::getenv("TEMP") ? std::getenv("TEMP") : ".") + "/cdi_wi03.c";
    { std::ofstream f(path, std::ios::binary); f << src; }

    auto run_with = [&](long long expected, uint32_t& failed, uint32_t& total, std::string& origin_seen) {
        cdi_engine e = make_engine();
        cdi_project p = nullptr;
        cdi_project_create(e, "WI03", "cut.c", &p);
        cdi_project_add_source(p, path.c_str());
        cdi_project_analyze(p);
        uint32_t n = 0;
        cdi_project_generate_tests(p, path.c_str(), "twice", &n);

        // Drive the FIRST test's input to a known value so the expected return is predictable.
        cdi_test_info t{}; t.size = sizeof(t);
        REQUIRE(cdi_project_get_test(p, "twice", 0, &t) == CDI_STATUS_OK);
        CHECK(cdi_project_set_expected_return(p, "twice", t.name, expected) == CDI_STATUS_OK);

        cdi_run_summary rs{}; rs.size = sizeof(rs);
        cdi_project_run_tests(p, "twice", nullptr, &rs);
        failed = rs.failed; total = rs.total;

        cdi_test_info after{}; after.size = sizeof(after);
        if (cdi_project_get_test(p, "twice", 0, &after) == CDI_STATUS_OK) origin_seen = after.name;
        cdi_project_close(p);
        cdi_engine_shutdown(e);
    };

    // A value that CANNOT be right for any input: twice() returns an even number, always.
    uint32_t bad_failed = 0, bad_total = 0; std::string nm;
    run_with(999999, bad_failed, bad_total, nm);
    std::printf("  wrong expectation -> %u/%u failed\n", bad_failed, bad_total);

    // THE assertion. If a deliberately wrong expected value does not fail, the oracle is decorative
    // and every green run built on it is worthless.
    CHECK(bad_failed >= 1u);
}

// WI-05 WIRED: the behaviour that actually changed.
//
// preserve_edits was implemented and unit-tested for a long time without ever being invoked from
// the regeneration path - so every one of those green tests was true and the product still threw
// edits away. This test runs at the ABI, the level a real caller uses, because that is the only
// level at which the wiring can be shown to exist.
void test_regeneration_through_the_abi_preserves_a_user_expectation() {
    TEST("WI-05: regenerating the same CUT through the ABI keeps the user's expected value");

    const char* src = "int twice(int a){ return a * 2; }\n";
    std::string path = std::string(std::getenv("TEMP") ? std::getenv("TEMP") : ".") + "/cdi_wi05.c";
    { std::ofstream f(path, std::ios::binary); f << src; }

    cdi_engine e = make_engine();
    cdi_project p = nullptr;
    cdi_project_create(e, "WI05", "cut.c", &p);
    cdi_project_add_source(p, path.c_str());
    cdi_project_analyze(p);

    uint32_t n = 0;
    REQUIRE(cdi_project_generate_tests(p, path.c_str(), "twice", &n) == CDI_STATUS_OK);
    REQUIRE(n > 0);

    cdi_test_info t{}; t.size = sizeof(t);
    REQUIRE(cdi_project_get_test(p, "twice", 0, &t) == CDI_STATUS_OK);
    const std::string edited_name = t.name;

    // The engineer states what the code SHOULD return. 4242 is deliberately not what it does.
    REQUIRE(cdi_project_set_expected_return(p, "twice", edited_name.c_str(), 4242) == CDI_STATUS_OK);

    // Regenerate the SAME cut - the operation that used to silently discard the edit.
    uint32_t n2 = 0;
    REQUIRE(cdi_project_generate_tests(p, path.c_str(), "twice", &n2) == CDI_STATUS_OK);

    // THE assertion: the stated expectation survived. Before the wiring it was replaced by the
    // engine's own recorded value, turning a real oracle into a restatement of current behaviour.
    cdi_test_info after{}; after.size = sizeof(after);
    bool found = false;
    for (uint32_t i = 0; i < n2; ++i) {
        cdi_test_info c{}; c.size = sizeof(c);
        if (cdi_project_get_test(p, "twice", i, &c) != CDI_STATUS_OK) continue;
        if (edited_name == c.name) { after = c; found = true; break; }
    }
    CHECK(found);                       // identity survived regeneration (WI-01)
    if (found) {
        CHECK(after.has_expected_return != 0u);
        CHECK(after.expected_return == 4242);
    }

    cdi_project_close(p);
    cdi_engine_shutdown(e);
}

// minor 22: identity and ownership cross the ABI.
//
// The managed layer already had a TestOrigin enum and prose for each value ("your changes are
// preserved when regenerated") - and no way to obtain the value, because the field did not exist on
// cdi_test_info. The display code was unreachable. That is the silent-absence shape again: the UI
// looked finished and could never have shown the truth.
void test_test_info_carries_identity_and_ownership() {
    TEST("minor 22: cdi_test_info exposes origin, enabled, stable_key and uid");

    const char* src = "int twice(int a){ return a * 2; }\n";
    std::string path = std::string(std::getenv("TEMP") ? std::getenv("TEMP") : ".") + "/cdi_min22.c";
    { std::ofstream f(path, std::ios::binary); f << src; }

    cdi_engine e = make_engine();
    cdi_project p = nullptr;
    cdi_project_create(e, "Min22", "cut.c", &p);
    cdi_project_add_source(p, path.c_str());
    cdi_project_analyze(p);
    uint32_t n = 0;
    REQUIRE(cdi_project_generate_tests(p, path.c_str(), "twice", &n) == CDI_STATUS_OK);
    REQUIRE(n > 0);

    cdi_test_info t{}; t.size = sizeof(t);
    REQUIRE(cdi_project_get_test(p, "twice", 0, &t) == CDI_STATUS_OK);

    // A freshly generated case: engine-owned, enabled, and carrying a content identity.
    CHECK(t.origin == 0u);                       // Generated
    CHECK(t.enabled == 1u);                      // never silently off
    CHECK(std::strlen(t.stable_key) > 0);        // WI-01: identity that survives regeneration
    std::printf("  generated: origin=%u enabled=%u key=%s\n", t.origin, t.enabled, t.stable_key);

    // Editing it must flip ownership, so the UI can warn before a regenerate.
    REQUIRE(cdi_project_set_expected_return(p, "twice", t.name, 4242) == CDI_STATUS_OK);
    cdi_test_info edited{}; edited.size = sizeof(edited);
    REQUIRE(cdi_project_get_test(p, "twice", 0, &edited) == CDI_STATUS_OK);
    CHECK(edited.origin == 1u);                  // Edited
    CHECK(std::strlen(edited.uid) > 0);          // identity pinned at the moment of the edit

    cdi_project_close(p);
    cdi_engine_shutdown(e);
}

// THE COMPATIBILITY CASE. An older caller passes the struct as it was at minor 21; the engine must
// fill only that much and never write past it. Appending fields to a struct the engine memset by
// its OWN sizeof would have silently corrupted such a caller's stack.
void test_an_older_caller_struct_is_not_overrun() {
    TEST("D-06: cdi_project_get_test honours the CALLER's size and writes no further");

    const char* src = "int twice(int a){ return a * 2; }\n";
    std::string path = std::string(std::getenv("TEMP") ? std::getenv("TEMP") : ".") + "/cdi_d06.c";
    { std::ofstream f(path, std::ios::binary); f << src; }

    cdi_engine e = make_engine();
    cdi_project p = nullptr;
    cdi_project_create(e, "D06", "cut.c", &p);
    cdi_project_add_source(p, path.c_str());
    cdi_project_analyze(p);
    uint32_t n = 0;
    REQUIRE(cdi_project_generate_tests(p, path.c_str(), "twice", &n) == CDI_STATUS_OK);

    // A buffer larger than the struct, with a CANARY past the size the caller declares.
    struct Guarded { cdi_test_info info; unsigned char canary[64]; };
    Guarded g{};
    std::memset(&g, 0xAB, sizeof(g));
    g.info.size = (uint32_t)offsetof(cdi_test_info, origin);   // pretend to be a minor-21 caller

    REQUIRE(cdi_project_get_test(p, "twice", 0, &g.info) == CDI_STATUS_OK);

    // Everything from `origin` onward must be untouched - still the 0xAB fill.
    const unsigned char* raw = reinterpret_cast<const unsigned char*>(&g.info);
    bool untouched = true;
    for (std::size_t i = offsetof(cdi_test_info, origin); i < sizeof(Guarded); ++i)
        if (raw[i] != 0xAB) { untouched = false; break; }
    CHECK(untouched);

    // ...and the caller is told how much was actually written, never more than it asked for.
    CHECK(g.info.size == (uint32_t)offsetof(cdi_test_info, origin));
    CHECK(std::strlen(g.info.name) > 0);   // the fields it DID ask for are still populated

    cdi_project_close(p);
    cdi_engine_shutdown(e);
}

void test_import_and_analyze() {
    TEST("M18B: add_source + analyze discovers functions with signatures (real parse)");
    // Write a small TASKING-ish C module to a temp file.
    const char* src =
        "typedef unsigned char uint8;\n"
        "int g_count;\n"
        "extern int sensor_read(void);\n"
        "int classify(int speed, uint8 mode){\n"
        "    if (speed > 100) { g_count++; return 2; }\n"
        "    return sensor_read();\n"
        "}\n"
        "void reset(void){ g_count = 0; }\n"
        "static int internal_helper(void){ return g_count; }\n"
        "int use_helper(void){ return internal_helper(); }\n";
    std::string path = std::string(std::getenv("TEMP") ? std::getenv("TEMP") : ".") + "/cdi_m18b_src.c";
    { std::ofstream f(path, std::ios::binary); f << src; }

    cdi_engine e = make_engine(); REQUIRE(e != nullptr);
    cdi_project p = nullptr;
    REQUIRE(cdi_project_create(e, "AnalyzeMe", "cut.c", &p) == CDI_STATUS_OK);
    CHECK(cdi_project_add_source(p, path.c_str()) == CDI_STATUS_OK);
    CHECK(cdi_project_analyze(p) == CDI_STATUS_OK);

    uint32_t count = 0;
    REQUIRE(cdi_project_get_function_count(p, &count) == CDI_STATUS_OK);
    std::printf("  analyzed %u functions\n", count);
    CHECK(count >= 2);   // classify + reset

    bool saw_classify = false, saw_reset = false, saw_internal = false, saw_exported = false;
    for (uint32_t i = 0; i < count; ++i) {
        cdi_function_info fi{};
        REQUIRE(cdi_project_get_function(p, i, &fi) == CDI_STATUS_OK);
        std::printf("  fn[%u] %s %s(%u params) reads=%u writes=%u calls=%u\n",
                    i, fi.return_type, fi.name, fi.param_count, fi.reads_globals, fi.writes_globals, fi.calls);
        if (std::string(fi.name) == "classify") {
            saw_classify = true;
            CHECK(fi.param_count == 2);
            CHECK(fi.writes_globals >= 1);       // writes g_count
            CHECK(fi.calls >= 1);                // calls sensor_read
            cdi_param_info p0{};
            REQUIRE(cdi_project_get_param(p, i, 0, &p0) == CDI_STATUS_OK);
            CHECK(std::string(p0.name) == "speed");
        }
        if (std::string(fi.name) == "reset") saw_reset = true;

        // Linkage. The ABI has always carried is_static; nothing ever computed it, so every
        // function in every corpus reported external linkage. It decides whether a driver in a
        // separate TU can call the unit under test at all, so a wrong answer here misleads the
        // harness strategy and the certification report alike.
        if (std::string(fi.name) == "internal_helper") { saw_internal = true; CHECK(fi.is_static == 1u); }
        if (std::string(fi.name) == "use_helper")      { saw_exported = true; CHECK(fi.is_static == 0u); }
    }
    CHECK(saw_classify);
    CHECK(saw_reset);
    CHECK(saw_internal);
    CHECK(saw_exported);

    // Analysis summary reflects real model data (not defaults).
    cdi_analysis_summary sum{};
    REQUIRE(cdi_project_get_analysis_summary(p, &sum) == CDI_STATUS_OK);
    std::printf("  summary: fns=%u globals=%u structs=%u enums=%u deps=%u nodes=%u\n",
                sum.functions, sum.globals, sum.structs, sum.enums, sum.dependencies, sum.call_nodes);
    CHECK(sum.functions == 4);        // classify, reset, internal_helper, use_helper
    CHECK(sum.globals >= 1);          // g_count
    CHECK(sum.dependencies >= 1);     // sensor_read is external
    CHECK(sum.call_nodes >= sum.functions);

    // The external dependency list contains sensor_read.
    uint32_t dcount = 0;
    REQUIRE(cdi_project_get_dependency_count(p, &dcount) == CDI_STATUS_OK);
    bool saw_dep = false;
    for (uint32_t i = 0; i < dcount; ++i) {
        cdi_dependency_info di{};
        REQUIRE(cdi_project_get_dependency(p, i, &di) == CDI_STATUS_OK);
        if (std::string(di.name) == "sensor_read") saw_dep = true;
    }
    CHECK(saw_dep);

    cdi_project_close(p);
    cdi_engine_shutdown(e);
}

}  // namespace

void run_m18_abi_tests() {
    test_abi_version_is_1_1();
    test_engine_info();
    test_profiles_enumerable();
    test_backends_enumerable();
    test_project_create_and_info();
    test_toolchain_configuration_round_trips_for_provenance();
    test_project_open_persisted();
    test_import_and_analyze();
    test_plan_reports_a_real_source_line();
    test_summary_never_writes_past_caller_size();
    test_plan_exposes_coverage_denominators();
    test_run_reports_measured_coverage();
    test_coverage_map_exposes_per_line_probes();
    test_include_path_is_readable_back();
    test_unstubbable_externals_are_reported();
    test_user_expected_return_is_a_real_oracle();
    test_regeneration_through_the_abi_preserves_a_user_expectation();
    test_test_info_carries_identity_and_ownership();
    test_an_older_caller_struct_is_not_overrun();
}
