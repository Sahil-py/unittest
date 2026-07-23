#include "reporting/reporting.h"

#include <algorithm>
#include <cstdio>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace cdi::reporting {

using testmodel::TestProject;
using testmodel::TestCase;
using testmodel::RequirementSpec;
using testmodel::CoveragePlanData;

namespace {

std::string make_req_id(int n) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "REQ-%04d", n);
    return std::string(buf);
}

// Highest REQ-#### number already present (0 if none), so new ids never collide.
int max_req_number(const TestProject& p) {
    int hi = 0;
    for (const auto& r : p.requirements) {
        if (r.id.rfind("REQ-", 0) != 0) continue;
        int n = std::atoi(r.id.c_str() + 4);
        if (n > hi) hi = n;
    }
    return hi;
}

std::string trim(std::string_view s) {
    std::size_t a = 0, b = s.size();
    while (a < b && (unsigned char)s[a] <= ' ') ++a;
    while (b > a && (unsigned char)s[b - 1] <= ' ') --b;
    return std::string(s.substr(a, b - a));
}

}  // namespace

void RequirementsBuilder::derive_from_cases(TestProject& project) {
    std::unordered_map<std::string, std::string> text_to_id;   // requirement text -> id
    for (const auto& r : project.requirements) text_to_id[r.text] = r.id;
    int next = max_req_number(project) + 1;

    // Register a requirement per distinct link text, in first-appearance order.
    for (const auto& c : project.cases)
        for (const auto& link : c.requirement_links)
            if (text_to_id.find(link) == text_to_id.end()) {
                std::string id = make_req_id(next++);
                project.requirements.push_back(RequirementSpec{id, link, "strategy", "", "", "", ""});
                text_to_id[link] = id;
            }

    // Link each case to requirement ids (deduplicated, order-preserving).
    for (auto& c : project.cases) {
        c.requirement_ids.clear();
        std::unordered_set<std::string> seen;
        for (const auto& link : c.requirement_links) {
            auto it = text_to_id.find(link);
            if (it != text_to_id.end() && seen.insert(it->second).second)
                c.requirement_ids.push_back(it->second);
        }
    }
}

std::size_t RequirementsBuilder::import_delimited(TestProject& project, std::string_view text, char sep) {
    std::unordered_map<std::string, std::size_t> text_to_idx;
    for (std::size_t i = 0; i < project.requirements.size(); ++i)
        text_to_idx[project.requirements[i].text] = i;
    int next = max_req_number(project) + 1;

    std::size_t count = 0, pos = 0;
    while (pos <= text.size()) {
        std::size_t nl = text.find('\n', pos);
        std::string_view raw = text.substr(pos, nl == std::string_view::npos ? std::string_view::npos : nl - pos);
        pos = (nl == std::string_view::npos) ? text.size() + 1 : nl + 1;

        std::string line = trim(raw);
        if (line.empty() || line[0] == '#') continue;

        // Split into up to 4 fields: external_key, text, importance, asil.
        std::string f[4]; int fi = 0; std::size_t start = 0;
        for (std::size_t i = 0; i <= line.size() && fi < 4; ++i) {
            if (i == line.size() || line[i] == sep) {
                f[fi++] = trim(std::string_view(line).substr(start, i - start));
                start = i + 1;
            }
        }
        const std::string& ext = f[0];
        const std::string& body = f[1];
        if (body.empty()) continue;
        ++count;

        auto it = text_to_idx.find(body);
        if (it != text_to_idx.end()) {                 // enrich an existing requirement
            RequirementSpec& r = project.requirements[it->second];
            if (!ext.empty())  r.external_key = ext;
            if (!f[2].empty()) r.importance = f[2];
            if (!f[3].empty()) r.asil = f[3];
            if (r.source == "strategy") r.source = "strategy+import";
        } else {                                       // register a new imported requirement
            std::string id = make_req_id(next++);
            project.requirements.push_back(RequirementSpec{id, body, "import", f[2], f[3], "", ext});
            text_to_idx[body] = project.requirements.size() - 1;
        }
    }
    return count;
}

void capture_coverage_plan(const coverage::CoveragePlan& plan, TestProject& project) {
    using coverage::PointKind;
    auto kind_str = [](PointKind k) -> const char* {
        switch (k) {
            case PointKind::Statement:      return "statement";
            case PointKind::DecisionTrue:   return "decision-true";
            case PointKind::DecisionFalse:  return "decision-false";
            case PointKind::ConditionTrue:  return "condition-true";
            case PointKind::ConditionFalse: return "condition-false";
            case PointKind::Case:           return "case";
        }
        return "statement";
    };
    CoveragePlanData out;
    for (const auto& p : plan.points)
        out.points.push_back(testmodel::CoveragePointDef{p.id, kind_str(p.kind), p.line, p.text});
    for (const auto& d : plan.decisions)
        out.decisions.push_back(testmodel::CoverageDecisionDef{d.true_id, d.false_id, d.line, d.condition});
    for (const auto& c : plan.conditions)
        out.conditions.push_back(testmodel::CoverageConditionDef{c.true_id, c.false_id, c.line});
    project.coverage_plan = std::move(out);
}

CoverageRollup rollup_coverage(const CoveragePlanData& plan, const std::vector<std::uint32_t>& fired_ids) {
    std::unordered_set<std::uint32_t> fired(fired_ids.begin(), fired_ids.end());
    auto hit = [&](std::uint32_t id) { return fired.count(id) != 0; };
    CoverageRollup r;
    for (const auto& p : plan.points)
        if (p.kind == "statement" || p.kind == "case") { ++r.statements; if (hit(p.id)) ++r.statements_hit; }
    for (const auto& d : plan.decisions) {
        ++r.decisions;
        if (hit(d.true_id) && hit(d.false_id)) ++r.decisions_hit;
        r.branches += 2;
        if (hit(d.true_id))  ++r.branches_hit;
        if (hit(d.false_id)) ++r.branches_hit;
    }
    for (const auto& p : plan.points)
        if (p.kind == "case") { ++r.branches; if (hit(p.id)) ++r.branches_hit; }
    for (const auto& c : plan.conditions) {
        ++r.conditions;
        if (hit(c.true_id) && hit(c.false_id)) ++r.conditions_hit;
    }
    return r;
}

std::vector<std::uint32_t> project_fired_ids(const TestProject& project) {
    std::set<std::uint32_t> s;
    for (const auto& c : project.cases)
        for (auto id : c.coverage.covered_blocks) s.insert(id);
    return {s.begin(), s.end()};
}

std::vector<const TestCase*> tests_for_requirement(const TestProject& project,
                                                   const RequirementSpec& req) {
    std::vector<const TestCase*> out;
    for (const auto& c : project.cases) {
        bool linked = std::find(c.requirement_ids.begin(), c.requirement_ids.end(), req.id)
                      != c.requirement_ids.end();
        if (!linked && c.requirement_ids.empty())      // fall back to text link if ids not populated
            linked = std::find(c.requirement_links.begin(), c.requirement_links.end(), req.text)
                     != c.requirement_links.end();
        if (linked) out.push_back(&c);
    }
    return out;
}

std::vector<std::uint32_t> requirement_fired_ids(const TestProject& project, std::string_view req_id) {
    const RequirementSpec* req = project.find_requirement(req_id);
    if (!req) return {};
    std::set<std::uint32_t> s;
    for (const TestCase* c : tests_for_requirement(project, *req))
        for (auto id : c->coverage.covered_blocks) s.insert(id);
    return {s.begin(), s.end()};
}

std::string requirement_status(const TestProject& project, const RequirementSpec& req) {
    auto tests = tests_for_requirement(project, req);
    if (tests.empty()) return "no-tests";
    bool any_result = false, any_fail = false;
    for (const TestCase* c : tests) {
        using R = testmodel::ExecutionRecord::Result;
        if (c->last_result != R::Unknown) any_result = true;
        if (c->last_result == R::Fail || c->last_result == R::Error || c->last_result == R::Crash)
            any_fail = true;
    }
    if (any_fail) return "failed";
    return any_result ? "verified" : "not-run";
}

}  // namespace cdi::reporting
