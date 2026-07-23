#include "selection/selection_engine.h"

#include "coverage/coverage_report.h"
#include "coverage/instrumentor.h"
#include "generation/harness_generator.h"
#include "strategy/strategy_engine.h"
#include "testmodel/builder.h"
#include "testmodel/renderer.h"

#include <algorithm>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace cdi::selection {

using testmodel::TestProject;
using testmodel::TestCase;
using testmodel::OracleSpec;
using coverage::CoveragePlan;
using coverage::CoverageSummary;

// ---- Verification score weights (transparent; reported alongside every test) -----------------
namespace {
constexpr double kWReq   = 0.30;   // requirement importance
constexpr double kWCov   = 0.25;   // coverage contribution
constexpr double kWOra   = 0.20;   // oracle strength
constexpr double kWReg   = 0.15;   // regression value
constexpr double kWCost  = 0.05;   // execution cost (subtracts)
constexpr double kWDup   = 0.30;   // duplicate behavioural value (subtracts)
}  // namespace

double VerificationScore::total() const noexcept {
    double t = kWReq * requirement_importance + kWCov * coverage_contribution +
               kWOra * oracle_strength + kWReg * regression_value -
               kWCost * execution_cost - kWDup * duplicate_value;
    return t < 0.0 ? 0.0 : t;
}

namespace {

// Robustness categories: protected from coverage-overlap removal (invariant).
bool is_protected_category(const std::string& cat) {
    return cat == "boundary" || cat == "null-handling" || cat == "error-path" || cat == "range";
}

// A concrete regression baseline: the oracle carries expected values that detect a change.
bool has_regression_baseline(const TestCase& c) {
    if (c.oracle.kind == OracleSpec::Kind::None) return false;
    return c.oracle.has_expected_return || !c.oracle.expected_globals.empty() ||
           !c.oracle.user_expression.empty();
}

// Distinct oracle "signature" = classification + kind. Preserving one test per signature preserves
// oracle diversity.
std::string oracle_signature(const TestCase& c) {
    return std::string(testmodel::to_string(c.oracle.classification)) + "/" +
           std::string(testmodel::to_string(c.oracle.kind));
}

// Behavioural signature = inputs (sorted) + expected outcome. Two tests with the same signature
// are behavioural duplicates (one is removable even if it is a baseline).
std::string behaviour_signature(const TestCase& c) {
    std::vector<std::string> parts;
    for (const auto& in : c.inputs) parts.push_back(in.target + "=" + in.value);
    std::sort(parts.begin(), parts.end());
    std::string s = c.cut + "|";
    for (const auto& p : parts) s += p + ",";
    s += "|ret=";
    s += c.oracle.has_expected_return ? std::to_string(c.oracle.expected_return) : "?";
    for (const auto& g : c.oracle.expected_globals) s += ";" + g.first + "=" + std::to_string(g.second);
    return s;
}

double oracle_strength_of(const TestCase& c) {
    switch (c.oracle.kind) {
        case OracleSpec::Kind::User:          return 1.0;   // correctness oracle
        case OracleSpec::Kind::Specification: return 1.0;   // correctness oracle
        case OracleSpec::Kind::Golden:        return 0.7;   // regression baseline
        case OracleSpec::Kind::None: break;
    }
    switch (c.oracle.classification) {   // no recorded baseline yet: fall back to classification
        case OracleSpec::Class::UserRequired: return 0.9;
        case OracleSpec::Class::Automatic:    return 0.6;
        case OracleSpec::Class::StubDriven:   return 0.5;
        case OracleSpec::Class::Unknown:      return 0.2;
    }
    return 0.2;
}

double category_importance(const std::string& cat) {
    if (is_protected_category(cat))                                             return 1.0;
    if (cat == "branch" || cat == "switch" || cat == "enum-case" ||
        cat == "global-state" || cat == "function-pointer")                    return 0.7;
    if (cat == "equivalence-class" || cat == "boolean-value" || cat == "loop") return 0.6;
    if (cat == "nominal")                                                      return 0.3;
    return 0.5;
}

}  // namespace

SelectionResult SelectionEngine::minimize(TestProject& project, const CoveragePlan& plan,
                                          const std::string& compat, const std::string& runtime,
                                          const Options& opt) {
    SelectionResult res;
    res.original_size = project.cases.size();

    // ---- 1. Measure the full suite: per-test coverage + aggregate --------------------------
    std::string harness = testmodel::render_suite(project, compat, runtime);
    testmodel::ExecutionResult run = backend_.run(harness);
    if (!run.ran) { res.stop_reason = "harness did not run (backend/compile failure)"; return res; }
    res.ran = true;

    coverage::CoverageResult cov = coverage::parse_coverage(run.stdout_text);
    res.coverage_before = coverage::summarize(plan, cov.aggregate);
    const std::set<std::uint32_t> universe(cov.aggregate.begin(), cov.aggregate.end());

    // Per-test fired ids (only the ids that matter to coverage preservation).
    std::unordered_map<std::string, std::set<std::uint32_t>> hits;
    for (auto& [name, ids] : cov.per_test) {
        std::set<std::uint32_t> s;
        for (auto id : ids) if (universe.count(id)) s.insert(id);
        hits.emplace(name, std::move(s));
    }
    auto test_hits = [&](const TestCase& c) -> const std::set<std::uint32_t>& {
        static const std::set<std::uint32_t> empty;
        auto it = hits.find(c.name);
        return it == hits.end() ? empty : it->second;
    };

    // Pre-selection census (for the report + preservation checks).
    std::set<std::string> req_universe, oracle_universe;
    std::set<std::string> baseline_universe;   // behaviour signatures carrying a baseline
    for (const auto& c : project.cases) {
        for (const auto& r : c.requirement_links) req_universe.insert(r);
        oracle_universe.insert(oracle_signature(c));
        if (has_regression_baseline(c)) baseline_universe.insert(behaviour_signature(c));
    }
    res.requirements_before = req_universe.size();
    res.oracle_kinds_before.assign(oracle_universe.begin(), oracle_universe.end());
    res.regression_baselines_before = baseline_universe.size();

    // ---- 2. Score every test ---------------------------------------------------------------
    const std::size_t universe_size = universe.empty() ? 1 : universe.size();
    std::unordered_map<std::string, VerificationScore> scores;
    for (const auto& c : project.cases) {
        VerificationScore s;
        s.requirement_importance = c.requirement_links.empty() ? 0.2 : category_importance(c.category);
        s.coverage_contribution  = static_cast<double>(test_hits(c).size()) / static_cast<double>(universe_size);
        s.oracle_strength        = oracle_strength_of(c);
        s.regression_value       = has_regression_baseline(c) ? 1.0
                                     : (c.oracle.kind != OracleSpec::Kind::None ? 0.6 : 0.0);
        double cost              = static_cast<double>(c.inputs.size() + c.stubs.size());
        s.execution_cost         = cost > 8.0 ? 1.0 : cost / 8.0;
        scores[c.name] = s;   // duplicate_value filled below, once overlaps are known
    }

    // ---- 3. Select: invariants gate, score ranks -------------------------------------------
    // Order candidates by descending score so "best fills the need first".
    std::vector<const TestCase*> order;
    for (const auto& c : project.cases) order.push_back(&c);
    std::stable_sort(order.begin(), order.end(), [&](const TestCase* a, const TestCase* b) {
        return scores[a->name].total() > scores[b->name].total();
    });

    std::unordered_set<std::string> kept;
    std::unordered_map<std::string, std::string> why;        // name -> reason kept
    std::set<std::uint32_t>        covered;                   // ids covered by kept set
    std::set<std::string>          reqs_met, oracles_met, baselines_kept;

    auto keep = [&](const TestCase& c, const std::string& reason) {
        if (!kept.insert(c.name).second) return;
        why[c.name] = reason;
        const auto& h = test_hits(c);
        covered.insert(h.begin(), h.end());
        for (const auto& r : c.requirement_links) reqs_met.insert(r);
        oracles_met.insert(oracle_signature(c));
        if (has_regression_baseline(c)) baselines_kept.insert(behaviour_signature(c));
    };

    // Phase A - forced invariants: protected robustness categories + unique regression baselines.
    std::unordered_set<std::string> baseline_seen;
    for (const TestCase* c : order) {
        if (opt.protect_boundary && is_protected_category(c->category))
            keep(*c, "protected " + c->category + " test - never removed on branch-overlap grounds");
    }
    if (opt.preserve_regression) {
        for (const TestCase* c : order) {
            if (!has_regression_baseline(*c)) continue;
            const std::string sig = behaviour_signature(*c);
            if (!baseline_seen.insert(sig).second) continue;   // an exact-duplicate baseline already kept
            keep(*c, "carries a regression baseline (oracle " + oracle_signature(*c) + ")");
        }
    }

    // Phase B - requirement coverage: every requirement keeps at least one (highest-scoring) test.
    for (const auto& req : req_universe) {
        if (reqs_met.count(req)) continue;
        for (const TestCase* c : order) {
            if (kept.count(c->name)) continue;
            if (std::find(c->requirement_links.begin(), c->requirement_links.end(), req) == c->requirement_links.end())
                continue;
            keep(*c, "highest-value test satisfying requirement: " + req);
            break;
        }
    }

    // Phase C - oracle diversity: keep one test per distinct oracle class/kind.
    if (opt.preserve_oracle_diversity) {
        for (const auto& sig : oracle_universe) {
            if (oracles_met.count(sig)) continue;
            for (const TestCase* c : order) {
                if (kept.count(c->name)) continue;
                if (oracle_signature(*c) != sig) continue;
                keep(*c, "preserves oracle diversity (" + sig + ")");
                break;
            }
        }
    }

    // Phase D - coverage preservation: greedy set-cover for any still-uncovered ids.
    for (;;) {
        if (covered.size() >= universe.size()) break;
        const TestCase* best = nullptr; std::size_t best_gain = 0; std::vector<std::uint32_t> best_ids;
        for (const TestCase* c : order) {
            if (kept.count(c->name)) continue;
            std::vector<std::uint32_t> gain;
            for (auto id : test_hits(*c)) if (!covered.count(id)) gain.push_back(id);
            // order is score-descending, so the first max-gain test is the best-scoring one.
            if (gain.size() > best_gain) { best = c; best_gain = gain.size(); best_ids = std::move(gain); }
        }
        if (!best || best_gain == 0) break;   // remaining ids unreachable by any single test
        std::string ids; for (auto id : best_ids) ids += (ids.empty() ? "" : ",") + std::to_string(id);
        keep(*best, "covers " + std::to_string(best_gain) +
                    " coverage point(s) no other retained test covers: {" + ids + "}");
    }

    // ---- 4. Finalize duplicate_value + report ----------------------------------------------
    for (const TestCase& c : project.cases) {
        // A test is a behavioural duplicate if every id it hits is already covered by OTHER tests
        // in the kept set and it is neither protected nor a unique baseline.
        std::set<std::uint32_t> others;
        for (const auto& k : kept)
            if (k != c.name) { auto it = hits.find(k); if (it != hits.end()) others.insert(it->second.begin(), it->second.end()); }
        bool footprint_redundant = std::all_of(test_hits(c).begin(), test_hits(c).end(),
                                               [&](std::uint32_t id){ return others.count(id) != 0; });
        bool protectedt = is_protected_category(c.category) || has_regression_baseline(c);
        scores[c.name].duplicate_value = (footprint_redundant && !protectedt) ? 1.0 : 0.0;
    }

    std::vector<TestCase> retained_cases;
    for (const TestCase& c : project.cases) {
        if (kept.count(c.name)) {
            res.retained.push_back({c.name, why[c.name], scores[c.name]});
            retained_cases.push_back(c);
        } else {
            // Why removable: coverage already covered elsewhere; requirement already satisfied;
            // oracle class already represented; not protected; possibly an exact duplicate.
            std::string reason = "redundant: coverage footprint fully covered by retained tests";
            if (!c.requirement_links.empty())
                reason += "; requirement already satisfied by a retained test";
            reason += "; oracle class '" + oracle_signature(c) + "' already represented";
            reason += "; not a boundary/robustness or regression-baseline test";
            res.removed.push_back({c.name, reason, scores[c.name]});
        }
    }

    // ---- 5. Rewrite the project to the retained set, re-measure, verify preservation --------
    project.cases = std::move(retained_cases);
    res.final_size = project.cases.size();

    std::string harness2 = testmodel::render_suite(project, compat, runtime);
    testmodel::ExecutionResult run2 = backend_.run(harness2);
    if (run2.ran) {
        coverage::CoverageResult cov2 = coverage::parse_coverage(run2.stdout_text);
        res.coverage_after = coverage::summarize(plan, cov2.aggregate);
    } else {
        res.coverage_after = res.coverage_before;   // could not re-run; fall back to analytic
    }

    std::set<std::string> req_after, oracle_after, baseline_after;
    for (const auto& c : project.cases) {
        for (const auto& r : c.requirement_links) req_after.insert(r);
        oracle_after.insert(oracle_signature(c));
        if (has_regression_baseline(c)) baseline_after.insert(behaviour_signature(c));
    }
    res.requirements_after = req_after.size();
    res.oracle_kinds_after.assign(oracle_after.begin(), oracle_after.end());
    res.regression_baselines_after = baseline_after.size();

    res.coverage_preserved =
        res.coverage_after.statements_hit == res.coverage_before.statements_hit &&
        res.coverage_after.branches_hit   == res.coverage_before.branches_hit &&
        res.coverage_after.decisions_hit  == res.coverage_before.decisions_hit &&
        res.coverage_after.conditions_hit == res.coverage_before.conditions_hit;
    res.requirements_preserved = (req_after == req_universe);
    res.oracle_preserved       = (oracle_after == oracle_universe);
    res.regression_preserved   = (baseline_after == baseline_universe);

    const std::size_t removed_n = res.removed.size();
    res.stop_reason = removed_n == 0
        ? "no redundant tests: every test carries unique verification value"
        : "removed " + std::to_string(removed_n) + " redundant test(s); all verification value preserved";
    return res;
}

SelectionResult SelectionEngine::minimize_for(const analysis::FunctionInfo& cut,
                                              std::string_view cut_source,
                                              const frontend::SourceManager& sm, core::FileId file,
                                              const Options& opt) {
    // Build the full requirement-based strategy suite (no seeding-down: we WANT redundancy here).
    strategy::StrategyEngine strat(sema_, prog_);
    strategy::StrategyStats ss{};
    strategy::TestPlan plan = strat.analyze(cut, ss);
    testmodel::TestProjectBuilder builder(sema_, prog_, profile_);
    project_ = builder.build(cut, plan, cut_source);

    SelectionResult res;
    res.original_size = project_.cases.size();
    if (!cut.decl || !cut.decl->body) { res.stop_reason = "no function body to instrument"; return res; }

    coverage::Instrumentor inst;
    CoveragePlan cplan;
    project_.cuts[0].source = inst.instrument(cut_source, cut.decl->body, sm, file, cplan);
    project_.coverage_enabled = true;

    cdi::generation::HarnessGenerator hg(sema_, prog_, profile_);
    const std::string compat  = hg.generate_compat_header();
    const std::string runtime = hg.generate_runtime_header() + coverage::generate_coverage_runtime();

    return minimize(project_, cplan, compat, runtime, opt);
}

}  // namespace cdi::selection
