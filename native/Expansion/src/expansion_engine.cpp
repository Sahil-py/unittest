#include "expansion/expansion_engine.h"

#include "coverage/coverage_report.h"
#include "coverage/instrumentor.h"
#include "generation/harness_generator.h"
#include "strategy/strategy_engine.h"
#include "testmodel/builder.h"
#include "testmodel/renderer.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <unordered_set>

namespace cdi::expansion {

using testmodel::TestProject;
using testmodel::TestCase;
using testmodel::InputValue;
using coverage::CoveragePlan;
using coverage::CoverageSummary;

namespace {

std::string trim(std::string_view s) {
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return std::string(s.substr(a, b - a));
}
bool is_int_literal(const std::string& s, long long& v) {
    if (s.empty()) return false;
    char* end = nullptr;
    v = std::strtoll(s.c_str(), &end, 0);
    return end && *end == '\0';
}

// A parameter-vs-constant comparison parsed from a decision condition.
struct Parsed { bool ok = false; std::string param; std::string op; long long k = 0; };

std::string flip_op(const std::string& op) {
    if (op == "<") return ">"; if (op == ">") return "<";
    if (op == "<=") return ">="; if (op == ">=") return "<=";
    return op;   // == and != are symmetric
}

Parsed parse_condition(const std::string& cond, const std::vector<std::string>& params) {
    // Find a top-level relational/equality operator.
    static const char* ops[] = {"<=", ">=", "==", "!=", "<", ">"};
    int depth = 0;
    for (std::size_t i = 0; i < cond.size(); ++i) {
        char c = cond[i];
        if (c == '(') ++depth; else if (c == ')') --depth;
        if (depth != 0) continue;
        for (const char* op : ops) {
            std::size_t len = std::char_traits<char>::length(op);
            if (cond.compare(i, len, op) == 0) {
                // avoid matching '<' inside '<=' twice: the 2-char ops are tried first.
                std::string lhs = trim(std::string_view(cond).substr(0, i));
                std::string rhs = trim(std::string_view(cond).substr(i + len));
                Parsed p; long long v = 0;
                bool l_param = std::find(params.begin(), params.end(), lhs) != params.end();
                bool r_param = std::find(params.begin(), params.end(), rhs) != params.end();
                if (l_param && is_int_literal(rhs, v)) { p = {true, lhs, op, v}; return p; }
                if (r_param && is_int_literal(lhs, v)) { p = {true, rhs, flip_op(op), v}; return p; }
                return p;   // operator found but not param-vs-const -> not drivable
            }
        }
    }
    return {};
}

// Value that makes `param op k` equal to `want_true`.
long long flip_value(const Parsed& p, bool want_true) {
    const std::string& op = p.op; long long k = p.k;
    if (op == ">")  return want_true ? k + 1 : k;
    if (op == ">=") return want_true ? k : k - 1;
    if (op == "<")  return want_true ? k - 1 : k;
    if (op == "<=") return want_true ? k : k + 1;
    if (op == "==") return want_true ? k : k + 1;
    if (op == "!=") return want_true ? k + 1 : k;
    return k;
}

}  // namespace

ExpansionResult ExpansionEngine::expand(const analysis::FunctionInfo& cut,
                                        std::string_view cut_source,
                                        const frontend::SourceManager& sm, core::FileId file,
                                        double target_pct, int max_iterations, bool seed_minimal) {
    ExpansionResult result;

    // 1. Initial requirement-based tests.
    strategy::StrategyEngine strat(sema_, prog_);
    strategy::StrategyStats ss{};
    strategy::TestPlan plan = strat.analyze(cut, ss);
    testmodel::TestProjectBuilder builder(sema_, prog_, profile_);
    project_ = builder.build(cut, plan, cut_source);

    if (seed_minimal) {
        // Keep only nominal (no-input) tests, to demonstrate expansion recovering coverage.
        std::vector<TestCase> keep;
        for (auto& c : project_.cases) if (c.inputs.empty()) keep.push_back(c);
        project_.cases = std::move(keep);
    }
    result.initial_tests = project_.cases.size();

    if (!cut.decl || !cut.decl->body) { result.stop_reason = "no function body to instrument"; return result; }

    // 2. Instrument.
    coverage::Instrumentor inst;
    CoveragePlan cplan;
    std::string instrumented = inst.instrument(cut_source, cut.decl->body, sm, file, cplan);
    project_.cuts[0].source = instrumented;
    project_.coverage_enabled = true;

    // 3. Compat + runtime (+ coverage runtime).
    cdi::generation::HarnessGenerator hg(sema_, prog_, profile_);
    const std::string compat = hg.generate_compat_header();
    const std::string runtime = hg.generate_runtime_header() + coverage::generate_coverage_runtime();

    // Parameter names/types for value derivation.
    std::vector<std::string> params;
    for (const auto& p : project_.cuts[0].params) params.push_back(p.name);
    auto param_type = [&](const std::string& n) -> std::string {
        for (const auto& p : project_.cuts[0].params) if (p.name == n) return p.type_text;
        return "int";
    };

    // Signatures of inputs already present (dedup: never regenerate an equivalent test).
    std::unordered_set<std::string> signatures;
    for (const auto& c : project_.cases)
        for (const auto& in : c.inputs) signatures.insert(in.target + "=" + in.value);

    int next_id = 0;
    for (auto& c : project_.cases) next_id = std::max(next_id, c.id);

    // 4. Iterate: render -> execute -> measure -> close gaps.
    for (int iter = 0; iter < max_iterations; ++iter) {
        std::string harness = testmodel::render_suite(project_, compat, runtime);
        testmodel::ExecutionResult run = backend_.run(harness);
        if (!run.ran) { result.stop_reason = "harness did not run (backend/compile failure)"; return result; }
        result.ran = true;
        result.iterations = iter + 1;

        coverage::CoverageResult cov = coverage::parse_coverage(run.stdout_text);
        std::unordered_set<std::uint32_t> fired(cov.aggregate.begin(), cov.aggregate.end());
        CoverageSummary sum = coverage::summarize(cplan, cov.aggregate);
        if (iter == 0) result.initial = sum;
        result.final_ = sum;

        if (sum.decision_pct() >= target_pct && sum.statement_pct() >= target_pct) {
            result.stop_reason = "coverage target reached";
            break;
        }

        // Close uncovered decision outcomes.
        std::size_t added_this_iter = 0;
        for (const auto& d : cplan.decisions) {
            for (int outcome = 0; outcome < 2; ++outcome) {
                const bool want_true = (outcome == 0);
                std::uint32_t id = want_true ? d.true_id : d.false_id;
                if (fired.count(id)) continue;   // already covered

                Parsed p = parse_condition(d.condition, params);
                const char* out_name = want_true ? "true" : "false";
                if (!p.ok) {
                    result.remaining.push_back({"decision '" + d.condition + "' (" + out_name + ")",
                        "requires symbolic reasoning (non-parameter or complex condition)", d.line});
                    continue;
                }
                long long v = flip_value(p, want_true);
                std::string val = std::to_string(v);
                std::string sig = p.param + "=" + val;
                if (signatures.count(sig)) { ++result.duplicates_avoided; continue; }

                TestCase tc;
                tc.id = ++next_id;
                tc.cut = project_.cuts[0].name;
                tc.category = "branch";
                tc.name = "test_" + std::to_string(tc.id) + "_expand_" + p.param + "_" + val;
                for (char& ch : tc.name) if (!(std::isalnum((unsigned char)ch) || ch == '_')) ch = '_';
                tc.inputs.push_back(InputValue{InputValue::Kind::Parameter, p.param, param_type(p.param), val});
                for (const auto& e : plan.external_deps)
                    tc.stubs.push_back(testmodel::StubConfig{std::string(e), false, 0, false, 0});
                std::string gap = "decision '" + d.condition + "' " + out_name + " at line " + std::to_string(d.line);
                tc.requirement_links.push_back("coverage gap: " + gap);
                tc.justification = "closes " + gap + " by setting " + p.param + "=" + val +
                                   "; existing tests never drove this outcome";
                signatures.insert(sig);
                project_.cases.push_back(std::move(tc));

                result.added.push_back({project_.cases.back().name,
                    "branch/decision coverage", gap,
                    "no existing test made '" + d.condition + "' evaluate " + out_name});
                ++added_this_iter;
                ++result.added_tests;
            }
        }

        if (added_this_iter == 0) {
            result.stop_reason = result.remaining.empty()
                ? "no further parameter-driven opportunities"
                : "remaining gaps require symbolic reasoning or are unreachable";
            break;
        }
        if (iter + 1 == max_iterations) result.stop_reason = "iteration limit reached";
    }

    // Deduplicate the remaining-uncovered list (a gap may be seen every iteration).
    std::sort(result.remaining.begin(), result.remaining.end(),
              [](const UncoveredItem& a, const UncoveredItem& b){ return a.element < b.element; });
    result.remaining.erase(std::unique(result.remaining.begin(), result.remaining.end(),
        [](const UncoveredItem& a, const UncoveredItem& b){ return a.element == b.element; }),
        result.remaining.end());
    return result;
}

}  // namespace cdi::expansion
