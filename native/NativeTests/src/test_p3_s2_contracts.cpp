//==============================================================================
// P3 Stage 2 - S2.0 CONTRACTS. Value-type DTOs + interfaces only: equality, hashing, copy/move,
// Selection factories, DispatchMap lookup, BuildArtifactHandle lifetime, RunReport helpers, BuildFailure,
// HeaderBundle value semantics, and the BuildSignature/DataFingerprint two-axis separation.
// NO behaviour: no render, no compile, no Engine execution, no filesystem, no cache, no dispatch.
//==============================================================================

#include "buildorchestrator/build_artifact.h"
#include "buildorchestrator/build_artifact_handle.h"
#include "buildorchestrator/build_failure.h"
#include "buildorchestrator/build_signature.h"
#include "buildorchestrator/build_trace.h"
#include "buildorchestrator/compiled_exe.h"
#include "buildorchestrator/data_fingerprint.h"
#include "buildorchestrator/dispatch_map.h"
#include "buildorchestrator/header_bundle.h"
#include "buildorchestrator/render_request.h"
#include "buildorchestrator/run_report.h"
#include "buildorchestrator/selection.h"
#include "buildorchestrator/test_identity.h"
#include "buildorchestrator/test_outcome.h"

#include "test_harness.h"

#include <cstring>
#include <memory>
#include <unordered_set>
#include <utility>

namespace {

using namespace cdi::build;
using cdi::testmodel::ExecStatus;

void test_s2_test_identity_equality_and_hash() {
    TEST("S2.0: TestIdentity value equality, ordering and deterministic hashing");
    TestIdentity a{"unit.c", "f", "n"};
    TestIdentity b{"unit.c", "f", "n"};
    TestIdentity c{"unit.c", "f", "other"};
    CHECK(a == b);
    CHECK(a != c);
    CHECK((a < c) || (c < a));                 // a total order exists (defaulted <=>)

    TestIdentity::Hash h;
    CHECK(h(a) == h(b));                        // equal values -> equal hash
    CHECK(h(a) != h(c));                        // (overwhelmingly) distinct values -> distinct hash

    std::unordered_set<TestIdentity, TestIdentity::Hash> set;
    set.insert(a);
    CHECK(set.count(b) == 1u);                  // usable as an unordered key
    CHECK(to_string(a) == "unit.c::f::n");
}

void test_s2_selection_factories() {
    TEST("S2.0: Selection factories - all/one/subset and the One=>size-1 invariant");
    Selection all = Selection::all();
    CHECK(all.matches_all());
    CHECK(all.kind == Selection::Kind::All);
    CHECK(all.ids.empty());

    Selection one = Selection::one(TestIdentity{"u", "c", "t"});
    CHECK(one.kind == Selection::Kind::One);
    CHECK(one.ids.size() == 1u);
    CHECK(!one.matches_all());

    Selection sub = Selection::subset({ {"u", "c", "t1"}, {"u", "c", "t2"} });
    CHECK(sub.kind == Selection::Kind::Subset);
    CHECK(sub.ids.size() == 2u);
    CHECK(to_string(sub) == "subset(2)");
}

void test_s2_dispatch_map_lookup() {
    TEST("S2.0: DispatchMap resolves identity->index and reports misses");
    DispatchMap m;
    m.ordered = { {"u", "c", "t0"}, {"u", "c", "t1"}, {"u", "c", "t2"} };
    CHECK(m.size() == 3u);

    auto idx = m.index_of({"u", "c", "t1"});
    REQUIRE(idx.has_value());
    CHECK(*idx == 1);
    CHECK(!m.index_of({"u", "c", "missing"}).has_value());
    CHECK(m.at(2).name == "t2");
}

void test_s2_build_signature_equality_and_hash() {
    TEST("S2.0: BuildSignature value equality + deterministic hashing (cache key)");
    BuildSignature s1{42, "gcc-host", "v1", "g1"};
    BuildSignature s2{42, "gcc-host", "v1", "g1"};
    CHECK(s1 == s2);

    BuildSignature::Hash sh;
    CHECK(sh(s1) == sh(s2));

    BuildSignature s3 = s1;                     // copy
    s3.code_hash = 43;
    CHECK(!(s1 == s3));
    CHECK(sh(s1) != sh(s3));
}

void test_s2_signature_datafingerprint_separation() {
    TEST("S2.0: two-axis separation - a data-only change leaves the code signature identical");
    BuildSignature code{100, "host-msvc", "", "g"};
    BuildSignature code_same = code;            // no code-axis change
    DataFingerprint data_a{ { {"u.c", 1} } };
    DataFingerprint data_b{ { {"u.c", 2} } };   // ONLY the test data changed

    CHECK(code == code_same);                   // build (code) axis unchanged -> cache would HIT
    CHECK(!(data_a == data_b));                 // data axis differs
    CHECK(data_a.combined() != data_b.combined());
    // The two axes are distinct types and cannot be conflated (compile-time guarantee).
}

void test_s2_build_failure_construction() {
    TEST("S2.0: BuildFailure carries stage/message/log and names its stage");
    BuildFailure f{BuildFailure::Stage::Render, "render incomplete", "unsupported: __far"};
    CHECK(std::strcmp(f.stage_name(), "render") == 0);
    CHECK(f.message == "render incomplete");

    BuildFailure compile{BuildFailure::Stage::Compile, "cl failed", "log"};
    CHECK(std::strcmp(compile.stage_name(), "compile") == 0);
    BuildFailure copy = compile;
    CHECK(compile == copy);
}

void test_s2_header_bundle_value() {
    TEST("S2.0: HeaderBundle is an independent value (copies do not alias)");
    HeaderBundle hb{"/* compat */", "/* runtime */"};
    HeaderBundle copy = hb;
    CHECK(hb == copy);
    copy.runtime = "changed";
    CHECK(!(hb == copy));                        // copy is independent of the original
    CHECK(hb.runtime == "/* runtime */");
}

void test_s2_test_outcome_and_run_report() {
    TEST("S2.0: TestOutcome + RunReport helpers (built/passed, build short-circuit)");
    RunReport ok;
    CHECK(ok.built());                           // no build_status => built
    ok.outcomes.push_back(TestOutcome{ TestIdentity{"u", "c", "t1"}, ExecStatus::Ok,    true,  5, "" });
    ok.outcomes.push_back(TestOutcome{ TestIdentity{"u", "c", "t2"}, ExecStatus::Crash, false, 7, "" });
    CHECK(ok.passed() == 1u);

    RunReport failed;
    failed.build_status = BuildFailure{BuildFailure::Stage::Compile, "boom", "log"};
    CHECK(!failed.built());
    CHECK(failed.outcomes.empty());              // build failure => no outcomes (frozen short-circuit shape)
    REQUIRE(failed.build_status.has_value());
    CHECK(std::strcmp(failed.build_status->stage_name(), "compile") == 0);
}

void test_s2_build_artifact_handle_lifetime() {
    TEST("S2.0: BuildArtifactHandle keeps the artifact alive via shared ownership");
    BuildArtifactHandle h;
    CHECK(!h.valid());
    {
        auto art = std::make_shared<BuildArtifact>();
        art->exe_path = "harness.exe";
        art->signature.code_hash = 77;
        art->dispatch_map.ordered = { {"u", "c", "t0"} };
        h.artifact = art;
    }                                            // local shared_ptr gone; handle still owns it
    REQUIRE(h.valid());
    CHECK(h.get().exe_path == "harness.exe");
    CHECK(h.get().signature.code_hash == 77u);
    CHECK(h.get().dispatch_map.size() == 1u);

    BuildArtifactHandle copy = h;                // cheap copy, shared ownership
    CHECK(copy.valid());
    CHECK(&copy.get() == &h.get());              // same underlying artifact
}

void test_s2_render_request_view() {
    TEST("S2.0: RenderRequest is a non-owning view + carries surfaced unsupported overrides");
    cdi::testmodel::TestProject proj;
    proj.source_unit = "unit.c";
    proj.coverage_enabled = true;

    RenderRequest rr;
    rr.project = &proj;
    rr.coverage_enabled = proj.coverage_enabled;   // S2.1 invariant: equals project->coverage_enabled
    CHECK(rr.source_unit() == "unit.c");
    CHECK(rr.coverage_enabled);

    rr.unsupported.push_back(
        StubOverrideNotice{"unit.c", "helper", "real", "no link-real in a self-contained harness"});
    CHECK(rr.unsupported.size() == 1u);
    CHECK(rr.unsupported.front().requested == "real");
}

void test_s2_copy_move_and_compiled_exe() {
    TEST("S2.0: copy/move value semantics + CompiledExe / Selection move");
    TestIdentity a{"u", "c", "n"};
    TestIdentity b = a;                          // copy
    CHECK(a == b);
    TestIdentity moved = std::move(a);
    CHECK(moved == b);

    Selection s = Selection::subset({ b });
    Selection s2 = std::move(s);                 // move a container-holding DTO
    CHECK(s2.ids.size() == 1u);

    CompiledExe ce{"harness.exe", "ok", true};
    CompiledExe ce_copy = ce;
    CHECK(ce == ce_copy);
    CHECK(ce.host_executes);
}

void test_s2_build_trace_shape() {
    TEST("S2.0: BuildTrace sink shape - disabled is a no-op, enabled collects (no pipeline behaviour)");
    BuildTrace off;
    off.append("build", "should not record");
    CHECK(!off.enabled());
    CHECK(off.lines().empty());

    BuildTrace on(true);
    on.append("build", "cache miss sig=abc");
    CHECK(on.enabled());
    CHECK(on.lines().size() == 1u);
    CHECK(on.lines().front() == "build: cache miss sig=abc");
}

}  // namespace

void run_p3_s2_tests() {
    test_s2_test_identity_equality_and_hash();
    test_s2_selection_factories();
    test_s2_dispatch_map_lookup();
    test_s2_build_signature_equality_and_hash();
    test_s2_signature_datafingerprint_separation();
    test_s2_build_failure_construction();
    test_s2_header_bundle_value();
    test_s2_test_outcome_and_run_report();
    test_s2_build_artifact_handle_lifetime();
    test_s2_render_request_view();
    test_s2_copy_move_and_compiled_exe();
    test_s2_build_trace_shape();
}
