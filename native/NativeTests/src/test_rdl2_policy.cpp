//==============================================================================
// RDL2 - LinkagePolicy. Two policies over the SAME exported facts:
//   CurrentPolicy            - today's behaviour: entry TU real, everything else stubbed.
//   DependencyClosurePolicy  - ANALYSIS ONLY: the RDL1 closure is real, the rest stubbed.
// Nothing here influences a build. The corpus dry-run comparison (Tasks 5/6) is gated on
// CDI_RDL1_DEPS so the suite stays self-contained without it.
//==============================================================================

#include "testmodel/linkage_policy.h"

#include "test_harness.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <set>
#include <sstream>
#include <string>

using namespace cdi::testmodel;

namespace {

DependencyFacts facts_from(const std::string& text) {
    std::istringstream in(text);
    return parse_dependency_facts(in);
}

// A refs B, B refs C, D is unrelated: enough to separate the two policies.
const char* kFacts =
    "DEF\tA\ta_fn\nDEF\tB\tb_fn\nDEF\tC\tc_fn\nDEF\tD\td_fn\n"
    "REF\tA\tb_fn\nREF\tA\thost_api\n"
    "REF\tB\tc_fn\n";

void test_rdl2_current_policy_is_todays_behaviour() {
    TEST("RDL2: CurrentPolicy links only the entry TU real; every other TU is stubbed");
    DependencyFacts f = facts_from(kFacts);
    LinkagePlan p = CurrentPolicy(f).plan("A");
    CHECK(p.policy == "CurrentPolicy");
    REQUIRE(p.real_tus.size() == 1);
    CHECK(p.real_tus[0] == "A");                       // the CUT's TU, nothing else
    CHECK(p.stubbed_tus.size() == 3);                  // B, C, D all stubbed
    CHECK(p.is_real("A"));
    CHECK(!p.is_real("B"));
    CHECK(p.decisions.size() == 4);                    // every TU accounted for, with a reason
    for (const auto& d : p.decisions) CHECK(!d.reason.empty());
}

void test_rdl2_current_policy_describes_the_build() {
    TEST("RDL2: CurrentPolicy describes the build; DependencyClosurePolicy is analysis-only");
    DependencyFacts f = facts_from(kFacts);
    CHECK(CurrentPolicy(f).affects_build());
    CHECK(!DependencyClosurePolicy(f).affects_build());   // dry-run: must never influence a build
}

void test_rdl2_closure_policy_links_the_closure() {
    TEST("RDL2: DependencyClosurePolicy links the transitive closure real, the rest stubbed");
    DependencyFacts f = facts_from(kFacts);
    LinkagePlan p = DependencyClosurePolicy(f).plan("A");
    REQUIRE(p.real_tus.size() == 3);
    CHECK(p.real_tus[0] == "A");                       // entry first
    CHECK(p.is_real("B"));                             // direct dependency
    CHECK(p.is_real("C"));                             // transitive dependency
    CHECK(!p.is_real("D"));                            // unreachable -> still stubbed
    REQUIRE(p.stubbed_tus.size() == 1);
    CHECK(p.stubbed_tus[0] == "D");
}

void test_rdl2_every_decision_carries_a_derived_reason() {
    TEST("RDL2: each TU's reason names the fact that caused it (Task 4)");
    DependencyFacts f = facts_from(kFacts);
    LinkagePlan p = DependencyClosurePolicy(f).plan("A");
    for (const auto& d : p.decisions) {
        CHECK(!d.reason.empty());
        if (d.translation_unit == "A") CHECK(d.reason.find("entry TU") != std::string::npos);
        // B was pulled in by a symbol, and the reason must say which one.
        if (d.translation_unit == "B") CHECK(d.reason.find("b_fn") != std::string::npos);
        if (d.translation_unit == "D") CHECK(d.linkage == Linkage::Stubbed);
    }
}

void test_rdl2_stub_impact_counts_functions_not_tus() {
    TEST("RDL2: stub impact - closure turns cross-TU calls real but inherits new externals");
    DependencyFacts f = facts_from(kFacts);
    StubImpact cur = measure_stub_impact(f, CurrentPolicy(f).plan("A"));
    // Today A stubs both of its externals: b_fn (a project symbol) and host_api (not ours).
    CHECK(cur.stubbed_functions == 2);
    CHECK(cur.real_functions == 0);

    StubImpact clo = measure_stub_impact(f, DependencyClosurePolicy(f).plan("A"));
    // b_fn and c_fn now reach real implementations; only host_api still needs a stub.
    CHECK(clo.real_functions == 2);
    REQUIRE(clo.stubbed_functions == 1);
    CHECK(clo.stubbed_symbols[0] == "host_api");
}

void test_rdl2_policies_are_deterministic() {
    TEST("RDL2: identical facts produce identical plans");
    DependencyFacts f = facts_from(kFacts);
    LinkagePlan a = DependencyClosurePolicy(f).plan("A");
    LinkagePlan b = DependencyClosurePolicy(f).plan("A");
    CHECK(a.real_tus == b.real_tus);
    CHECK(a.stubbed_tus == b.stubbed_tus);
    REQUIRE(a.decisions.size() == b.decisions.size());
    for (std::size_t i = 0; i < a.decisions.size(); ++i) {
        CHECK(a.decisions[i].translation_unit == b.decisions[i].translation_unit);
        CHECK(a.decisions[i].reason == b.decisions[i].reason);
    }
}

// Tasks 5 + 6 on the real corpus: dry-run comparison and measured stub interception impact.
void test_rdl2_corpus_dry_run() {
    TEST("RDL2: (optional) dry-run comparison on real facts via CDI_RDL1_DEPS");
    const char* p = std::getenv("CDI_RDL1_DEPS");
    if (!p || !*p) { CHECK(true); return; }
    std::ifstream in(p);
    if (!in) { CHECK(true); return; }
    DependencyFacts f = parse_dependency_facts(in);
    if (f.empty()) { CHECK(true); return; }

    CurrentPolicy cur(f);
    DependencyClosurePolicy clo(f);

    std::printf("  %-16s %-28s %5s %5s %7s %7s %7s\n",
                "ENTRY", "POLICY", "real", "stub", "fn_stub", "fn_real", "delta");
    for (const char* e : { "event_groups.i", "queue.i", "tasks.i", "stream_buffer.i" }) {
        LinkagePlan pc = cur.plan(e), pd = clo.plan(e);
        StubImpact ic = measure_stub_impact(f, pc), id = measure_stub_impact(f, pd);
        std::printf("  %-16s %-28s %5zu %5zu %7zu %7zu %7s\n", e, pc.policy.c_str(),
                    pc.real_tus.size(), pc.stubbed_tus.size(),
                    ic.stubbed_functions, ic.real_functions, "-");
        std::printf("  %-16s %-28s %5zu %5zu %7zu %7zu %+7d\n", "", pd.policy.c_str(),
                    pd.real_tus.size(), pd.stubbed_tus.size(),
                    id.stubbed_functions, id.real_functions,
                    (int)id.stubbed_functions - (int)ic.stubbed_functions);

        // Only the differences: TUs that CurrentPolicy stubs and the closure policy links real.
        std::string became;
        for (const auto& tu : pd.real_tus)
            if (!pc.is_real(tu)) { if (!became.empty()) became += " "; became += tu; }
        std::printf("      becomes-real TUs: [%s]\n", became.c_str());

        // Task 6, from the CUT's own point of view: of the externals this harness stubs TODAY, how
        // many still need a stub under the closure policy, and how many reach a real implementation?
        const std::set<std::string> still_stubbed(id.stubbed_symbols.begin(), id.stubbed_symbols.end());
        std::size_t today = 0, remain = 0;
        auto refs = f.referenced.find(e);
        if (refs != f.referenced.end())
            for (const auto& s : refs->second) { ++today; if (still_stubbed.count(s)) ++remain; }
        std::printf("      entry externals: today_stubbed=%zu still_stubbed=%zu become_real=%zu"
                    "  | inherited host-API stubs=%zu\n",
                    today, remain, today - remain, id.stubbed_functions - remain);
        CHECK(remain <= today);

        CHECK(pc.real_tus.size() == 1);                       // today: entry only
        CHECK(pd.real_tus.size() >= pc.real_tus.size());      // closure never links less
        CHECK(id.real_functions >= ic.real_functions);        // and never intercepts more calls
    }
    CHECK(true);
}

}  // namespace

void run_rdl2_tests() {
    test_rdl2_current_policy_is_todays_behaviour();
    test_rdl2_current_policy_describes_the_build();
    test_rdl2_closure_policy_links_the_closure();
    test_rdl2_every_decision_carries_a_derived_reason();
    test_rdl2_stub_impact_counts_functions_not_tus();
    test_rdl2_policies_are_deterministic();
    test_rdl2_corpus_dry_run();
}
