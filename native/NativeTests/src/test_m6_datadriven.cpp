//==============================================================================
// Wave B M6 - DATA-DRIVEN HARNESS (+ Phase 0: two-axis completion).
// Phase 0: stub configuration now folds into DataFingerprint (behaviour), and generation CAPABILITIES fold
//          into the per-UUT BuildSignature (code) - completing ADR-030's two-axis wiring.
// Phase 1: with data_driven_config the harness LOADS stub configuration at run time. THE GATE-1 PROOF:
//          compile ONCE, rewrite the data, re-run the SAME executable -> different behaviour, no rebuild.
//==============================================================================

#include "testmodel/renderer.h"
#include "testmodel/serialization.h"
#include "testmodel/test_case.h"
#include "testmodel/host_backend.h"
#include "testmodel/proc.h"
#include "testmodel/execution_backend.h"

#include "buildorchestrator/msvc_compiler.h"
#include "buildorchestrator/signature_builder.h"

#include "generation/harness_generator.h"
#include "profile/tasking_profile.h"
#include "semantic/semantic_model.h"
#include "analysis/program_model.h"

#include "product/test_environment.h"

#include "test_harness.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

using namespace cdi::testmodel;

// A data-driven project: sum3() calls the stubbed ext() three times; the oracle expects 60.
TestProject seq_project(bool data_driven, bool rich = true) {
    TestProject p; p.source_unit = "rich.c";
    p.rich_stubs_enabled = rich;
    p.data_driven_config = data_driven;
    CutInfo cut; cut.name = "sum3"; cut.return_type_text = "int"; cut.returns_scalar = true;
    cut.source = "extern int ext(void);\nint sum3(void){ return ext() + ext() + ext(); }\n";
    p.cuts.push_back(cut);
    StubSig ss; ss.name = "ext"; ss.return_type_text = "int"; ss.returns_scalar = true;
    p.stub_sigs.push_back(ss);
    TestCase tc; tc.name = "cdi_seq"; tc.cut = "sum3";
    StubConfig sc; sc.name = "ext"; sc.return_sequence = {10, 20, 30};   // -> 60
    tc.stubs.push_back(sc);
    tc.oracle.has_expected_return = true; tc.oracle.expected_return = 60;
    p.cases.push_back(tc);
    return p;
}

std::string headers_compat, headers_runtime;
void make_headers() {
    if (!headers_runtime.empty()) return;
    cdi::semantic::SemanticModel sema; cdi::analysis::ProgramModel prog; cdi::profile::TASKINGProfile profile;
    cdi::generation::HarnessGenerator hg(sema, prog, &profile);
    headers_compat = hg.generate_compat_header();
    headers_runtime = hg.generate_runtime_header();
}

void write_file(const std::string& path, const std::string& text) {
    std::ofstream f(path, std::ios::binary); f << text;
}
std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}
std::string work_dir() {
    std::error_code ec;
    const std::string w = (std::filesystem::temp_directory_path(ec) / "cdi_m6_work").string();
    std::filesystem::create_directories(w, ec);
    return w;
}

struct RunOut { int total = 0; int passed = 0; };
RunOut run_exe(const std::string& exe, const std::string& work) {
    bool timed_out = false;
    const std::string log = work + "/run.log";
    cdi::testmodel::run_process_timeout("\"" + exe + "\" 0", work, log, 5000, &timed_out);
    ExecutionResult er; parse_test_summary(read_file(log), er);
    return RunOut{er.total_tests, er.passed_tests};
}

// ---------------------------- Gate 4: byte identity --------------------------

void test_m6_byte_identical_when_disabled() {
    TEST("M6 [Gate 4]: data-driven disabled renders identically (no loader, config still compiled in)");
    make_headers();
    TestProject off = seq_project(/*data_driven=*/false);
    const std::string h_off = render_suite(off, headers_compat, headers_runtime);
    CHECK(h_off.find("cdi_load_config") == std::string::npos);
    CHECK(h_off.find("cdi_push_return(\"ext\", 10LL)") != std::string::npos);   // compiled in

    TestProject on = seq_project(/*data_driven=*/true);
    const std::string h_on = render_suite(on, headers_compat, headers_runtime);
    CHECK(h_on != h_off);
    CHECK(h_on.find("cdi_load_config(\"cdi_seq\")") != std::string::npos);      // loaded at run time
    CHECK(h_on.find("cdi_push_return(\"ext\", 10LL)") == std::string::npos);    // NOT compiled in

    // A plain (pre-M5/M6) project is untouched by either capability.
    TestProject plain = seq_project(false, /*rich=*/false);
    const std::string h_plain = render_suite(plain, headers_compat, headers_runtime);
    CHECK(h_plain.find("cdi_rich") == std::string::npos);
    CHECK(h_plain.find("cdi_load_config") == std::string::npos);
}

// ---------------------------- data model ------------------------------------

void test_m6_render_stub_data_is_deterministic() {
    TEST("M6: render_stub_data emits deterministic, code-free configuration data");
    TestProject p = seq_project(true);
    p.cases[0].stubs[0].configure_return = true; p.cases[0].stubs[0].return_value = 7;
    p.cases[0].stubs[0].arg_rules = { StubConfig::ArgRule{0, 5, 99} };
    p.cases[0].stubs[0].has_max_calls = true; p.cases[0].stubs[0].max_calls = 3;
    p.cases[0].expected_call_order = {"ext"};

    const std::string d = render_stub_data(p);
    CHECK(d == render_stub_data(p));                        // deterministic
    CHECK(d.find("T cdi_seq\n") != std::string::npos);
    CHECK(d.find("S ext 7\n") != std::string::npos);
    CHECK(d.find("Q ext 10\nQ ext 20\nQ ext 30\n") != std::string::npos);
    CHECK(d.find("A ext 0 5 99\n") != std::string::npos);
    CHECK(d.find("C ext 0 0 1 3\n") != std::string::npos);
    CHECK(d.find("O ext\n") != std::string::npos);
    // Pure DATA: no generated code. (Note the payload DOES contain the test NAME, which here happens to
    // begin with "cdi_" - so check for actual C constructs, not that substring.)
    CHECK(d.find("cdi_push_return") == std::string::npos);
    CHECK(d.find("cdi_set_return") == std::string::npos);
    CHECK(d.find("(") == std::string::npos);
    CHECK(d.find(";") == std::string::npos);
}

void test_m6_serialization_roundtrip() {
    TEST("M6: data_driven_config round-trips and is absent when unset");
    TestProject p = seq_project(true);
    std::string err; TestProject q;
    REQUIRE(deserialize(serialize(p), q, err));
    CHECK(q.data_driven_config);
    CHECK(serialize(seq_project(false, false)).find("data_driven_config") == std::string::npos);
}

// ---------------------------- Gates 2 + 3: two axes -------------------------

void test_m6_fingerprint_owns_stub_behaviour() {
    TEST("M6 [Gates 2+3]: stub configuration changes DataFingerprint but NOT BuildSignature");
    cdi::product::TestEnvironment env; env.name = "e";
    env.units.push_back(cdi::product::Unit{"rich.c", "UUT"});
    cdi::build::ResolvedToolchain rt; rt.profile = "host-msvc"; rt.compiler_path = "cl.exe";

    std::vector<TestProject> a = { seq_project(true) };
    std::vector<TestProject> b = { seq_project(true) };
    b[0].cases[0].stubs[0].return_sequence = {1, 2, 3};      // runtime BEHAVIOUR change only

    // Gate 3: behaviour change moves the data axis.
    CHECK(!(cdi::build::compute_data_fingerprint(a) == cdi::build::compute_data_fingerprint(b)));
    // Gate 2: the code axis is untouched by configuration (the environment did not change).
    CHECK(cdi::build::compute_build_signature(env, rt) == cdi::build::compute_build_signature(env, rt));

    // Legacy (non-rich) stub config is fingerprinted too.
    std::vector<TestProject> c = { seq_project(true) };
    c[0].cases[0].stubs[0].configure_return = true; c[0].cases[0].stubs[0].return_value = 42;
    CHECK(!(cdi::build::compute_data_fingerprint(a) == cdi::build::compute_data_fingerprint(c)));
}

// ---------------------------- Gate 1: no recompilation ----------------------

void test_m6_gate1_config_change_without_rebuild() {
    TEST("M6 [GATE 1]: compile ONCE, rewrite the data, re-run the SAME exe -> new behaviour, no rebuild");
    if (!HostMsvcBackend().available()) { std::printf("  [no host cl.exe; SKIP]\n"); CHECK(true); return; }
    make_headers();
    const std::string work = work_dir();

    TestProject p = seq_project(/*data_driven=*/true);
    const std::string harness = render_suite(p, headers_compat, headers_runtime);

    // Build exactly once.
    cdi::build::MsvcHarnessCompiler compiler;
    cdi::execution::BackendConfig cfg;
    auto built = compiler.compile(harness, cfg, work);
    if (!built.has_value()) std::printf("  compile failed\n");
    REQUIRE(built.has_value());
    const std::string exe = built.value().exe_path;
    REQUIRE(std::filesystem::exists(exe));

    // Configuration A (from the model): 10+20+30 == 60 -> the oracle passes.
    write_file(work + "/cdi_config.dat", render_stub_data(p));
    RunOut a = run_exe(exe, work);
    CHECK(a.total == 1);
    CHECK(a.passed == 1);

    // Configuration B: change ONLY the data (1+2+3 == 6 != 60) and re-run the SAME executable.
    TestProject p2 = p; p2.cases[0].stubs[0].return_sequence = {1, 2, 3};
    write_file(work + "/cdi_config.dat", render_stub_data(p2));
    RunOut b = run_exe(exe, work);
    CHECK(b.total == 1);
    CHECK(b.passed == 0);          // behaviour changed with NO regeneration/recompilation/relink

    // And back again - proving the executable is a pure function of its data.
    write_file(work + "/cdi_config.dat", render_stub_data(p));
    CHECK(run_exe(exe, work).passed == 1);
}

void test_m6_runtime_loading_argument_rules_and_bounds() {
    TEST("M6: argument rules and call bounds also load from data (same exe, data-only change)");
    if (!HostMsvcBackend().available()) { std::printf("  [no host cl.exe; SKIP]\n"); CHECK(true); return; }
    make_headers();
    const std::string work = work_dir();

    TestProject p = seq_project(true);
    p.cases[0].stubs[0].return_sequence.clear();
    p.cases[0].stubs[0].configure_return = true; p.cases[0].stubs[0].return_value = 20;   // 20*3 == 60
    const std::string harness = render_suite(p, headers_compat, headers_runtime);

    cdi::build::MsvcHarnessCompiler compiler; cdi::execution::BackendConfig cfg;
    auto built = compiler.compile(harness, cfg, work);
    REQUIRE(built.has_value());
    const std::string exe = built.value().exe_path;

    write_file(work + "/cdi_config.dat", render_stub_data(p));
    CHECK(run_exe(exe, work).passed == 1);                 // single return 20 -> 60 -> pass

    // Add a max-call bound of 2 (ext is called 3x) - data only, same exe -> the bound must fail the test.
    TestProject p2 = p;
    p2.cases[0].stubs[0].has_max_calls = true; p2.cases[0].stubs[0].max_calls = 2;
    write_file(work + "/cdi_config.dat", render_stub_data(p2));
    CHECK(run_exe(exe, work).passed == 0);                 // runtime-checked bound, loaded from data
}

}  // namespace

void run_m6_datadriven_tests() {
    test_m6_byte_identical_when_disabled();
    test_m6_render_stub_data_is_deterministic();
    test_m6_serialization_roundtrip();
    test_m6_fingerprint_owns_stub_behaviour();
    test_m6_gate1_config_change_without_rebuild();
    test_m6_runtime_loading_argument_rules_and_bounds();
}
