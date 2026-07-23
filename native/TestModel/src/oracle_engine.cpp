#include "testmodel/oracle_engine.h"
#include "testmodel/identity.h"

#include "testmodel/renderer.h"

#include <cstdlib>
#include <sstream>
#include <unordered_map>

namespace cdi::testmodel {

namespace {

// Parsed observations from a harness run, keyed by test name.
struct Observed {
    bool        has_ret = false;
    long long   ret = 0;
    std::vector<std::pair<std::string, long long>> stubs;    // stub name -> call count
    std::vector<std::pair<std::string, long long>> globals;  // global name -> value
    bool        result_seen = false;
    bool        passed = false;
    // WI-17: a DISABLED test reports SKIPPED. It is neither a pass nor a fail, and collapsing it
    // into either is a lie in a different direction - "passed" would manufacture assurance from a
    // check that never ran, "failed" would make disabling a test look like breaking it.
    bool        skipped = false;
};

std::unordered_map<std::string, Observed> parse_output(const std::string& out) {
    std::unordered_map<std::string, Observed> m;
    std::istringstream in(out);
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string tag; ls >> tag;
        if (tag == "CDI_TEST") {
            std::string name, kv; ls >> name >> kv;   // kv = "ret=<...>"
            if (kv.rfind("ret=", 0) == 0) {
                std::string v = kv.substr(4);
                if (v != "void" && v != "aggregate") {
                    m[name].has_ret = true; m[name].ret = std::strtoll(v.c_str(), nullptr, 10);
                }
            }
        } else if (tag == "CDI_REC") {
            std::string name, what, kv; ls >> name >> what >> kv;   // what=stub|global, kv=name=val
            auto eq = kv.find('=');
            if (eq != std::string::npos) {
                std::string key = kv.substr(0, eq);
                long long val = std::strtoll(kv.c_str() + eq + 1, nullptr, 10);
                if (what == "stub")   m[name].stubs.emplace_back(key, val);
                if (what == "global") m[name].globals.emplace_back(key, val);
            }
        } else if (tag == "CDI_RESULT") {
            std::string name, verdict; ls >> name >> verdict;
            m[name].result_seen = true;
            m[name].skipped = (verdict == "SKIPPED");
            m[name].passed  = (verdict == "PASS");
        }
    }
    return m;
}

std::unordered_map<std::string, std::size_t> index_cases(const TestProject& p) {
    std::unordered_map<std::string, std::size_t> idx;
    for (std::size_t i = 0; i < p.cases.size(); ++i) idx[p.cases[i].name] = i;
    return idx;
}

}  // namespace

bool OracleEngine::record_golden(TestProject& project) {
    // Render WITHOUT expected values -> the harness records actuals but asserts nothing but smoke.
    std::string src = render_suite(project, compat_, runtime_);
    ExecutionResult r = backend_.run(src);
    if (!r.ran) return false;

    auto obs = parse_output(r.stdout_text);
    for (auto& tc : project.cases) {
        auto it = obs.find(tc.name);
        if (it == obs.end()) continue;
        const Observed& o = it->second;
        if (o.has_ret) { tc.oracle.has_expected_return = true; tc.oracle.expected_return = o.ret; }
        for (const auto& [sname, count] : o.stubs)
            for (auto& sc : tc.stubs)
                if (sc.name == sname) { sc.expect_called = true; sc.expected_call_count = count; }
        tc.oracle.expected_globals.clear();
        for (const auto& [gname, val] : o.globals)
            tc.oracle.expected_globals.emplace_back(gname, val);
        tc.oracle.kind = OracleSpec::Kind::Golden;   // regression oracle
    }
    return true;
}

void OracleEngine::set_user_return(TestCase& tc, long long expected, bool specification) {
    tc.oracle.has_expected_return = true;
    tc.oracle.expected_return = expected;
    tc.oracle.kind = specification ? OracleSpec::Kind::Specification : OracleSpec::Kind::User;

    // WI-02/WI-03: setting an expected value IS the accepted edit. From here the test is
    // user-owned, and regeneration must not silently overwrite what an engineer asserted.
    //
    // The `uid` is minted at the same moment and from the CONTENT KEY of the case as it stands.
    // It must not be derived later: the moment the engine changes this test's inputs the content
    // key moves, and an identity assigned after that point would not match the edit being
    // preserved. This is the one instant where both are known to agree.
    if (tc.origin == TestCase::Origin::Generated) tc.origin = TestCase::Origin::Edited;

    // WI-04: mark THE FIELD, not the record. An engineer who corrected one expected value should
    // still receive better inputs from an improved generator - locking the whole case would make
    // every edit a decision to stop benefiting from the engine.
    tc.mark_edited("oracle.expected_return");
    if (tc.uid.empty()) {
        if (tc.stable_key.empty()) tc.stable_key = compute_stable_key(tc);
        tc.uid = "edit-" + tc.stable_key;
    }
}

VerificationReport OracleEngine::verify(TestProject& project, const std::string& run_id) {
    VerificationReport rep;
    rep.run_id = run_id;

    // Render WITH expected values -> the harness asserts actual == expected.
    std::string src = render_suite(project, compat_, runtime_);
    ExecutionResult r = backend_.run(src);
    rep.ran = r.ran;
    rep.detail = r.error_detail;          // carry the backend's diagnosis to the caller
    rep.status = to_string(r.status);
    rep.stdout_text = r.stdout_text;   // carries the coverage probe lines; see the header
    if (!r.ran) return rep;

    auto obs = parse_output(r.stdout_text);
    rep.total = r.total_tests;
    rep.passed = r.passed_tests;
    rep.failed = r.total_tests - r.passed_tests;

    for (auto& tc : project.cases) {
        ExecutionRecord rec;
        rec.backend = backend_.id();
        rec.timestamp = run_id;
        rec.run_id = run_id;   // M16: group records of one verification run
        auto it = obs.find(tc.name);
        if (it == obs.end()) {
            rec.result = ExecutionRecord::Result::Error;
        } else {
            const Observed& o = it->second;
            rec.result = !o.result_seen ? ExecutionRecord::Result::Error
                       : o.skipped        ? ExecutionRecord::Result::Skipped
                       : o.passed         ? ExecutionRecord::Result::Pass
                                          : ExecutionRecord::Result::Fail;
            if (o.has_ret) { rec.has_actual_return = true; rec.actual_return = o.ret; }
        }
        // A failing test that HAD a baseline (golden/user/spec) is a regression.
        // A SKIPPED test cannot be a regression - nothing executed, so nothing changed. Counting
        // it as one would make disabling a test look like breaking the build.
        const bool had_baseline = tc.oracle.kind != OracleSpec::Kind::None;
        rec.is_regression = (rec.result == ExecutionRecord::Result::Fail && had_baseline);
        if (rec.is_regression) ++rep.regressions;
        rep.results.emplace_back(tc.name, rec.result);
        tc.last_result = rec.result;
        tc.history.push_back(std::move(rec));
    }
    return rep;
}

}  // namespace cdi::testmodel
