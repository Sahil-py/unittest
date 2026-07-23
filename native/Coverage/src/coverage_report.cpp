#include "coverage/coverage_report.h"

#include <algorithm>
#include <sstream>
#include <unordered_set>

namespace cdi::coverage {

std::string generate_coverage_runtime() {
    std::string r;
    r += "/* CDI coverage runtime (plain C - survives TASKING ctc). */\n";
    r += "#ifndef CDI_COVERAGE_H\n#define CDI_COVERAGE_H\n#include <stdio.h>\n";
    r += "#define CDI_MAXCOV 16384\n";
    r += "static unsigned char cdi_cov_bits[CDI_MAXCOV];\n";
    r += "static void cdi_cov_mark(unsigned id){ if(id<CDI_MAXCOV) cdi_cov_bits[id]=1; }\n";
    r += "static int cdi_dec(unsigned t, unsigned f, int v){ cdi_cov_mark(v?t:f); return v; }\n";
    r += "static int cdi_cond(unsigned t, unsigned f, int v){ cdi_cov_mark(v?t:f); return v; }\n";
    r += "static void cdi_cov_reset(void){ unsigned i; for(i=0;i<CDI_MAXCOV;i++) cdi_cov_bits[i]=0; }\n";
    r += "static void cdi_cov_report(const char* t){ unsigned i; for(i=0;i<CDI_MAXCOV;i++) if(cdi_cov_bits[i]) printf(\"CDI_COV %s %u\\n\", t, i); }\n";
    r += "static void cdi_cov_touch(void){ (void)cdi_dec;(void)cdi_cond;(void)cdi_cov_reset;(void)cdi_cov_report;(void)cdi_cov_mark; }\n";
    r += "#endif\n";
    return r;
}

CoverageResult parse_coverage(const std::string& out) {
    CoverageResult res;
    std::unordered_set<std::uint32_t> agg;
    std::istringstream in(out);
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string tag, test; std::uint32_t id = 0;
        ls >> tag;
        if (tag != "CDI_COV") continue;
        ls >> test >> id;
        res.per_test[test].push_back(id);
        agg.insert(id);
    }
    res.aggregate.assign(agg.begin(), agg.end());
    std::sort(res.aggregate.begin(), res.aggregate.end());
    return res;
}

CoverageSummary summarize(const CoveragePlan& plan, const std::vector<std::uint32_t>& fired) {
    std::unordered_set<std::uint32_t> hit(fired.begin(), fired.end());
    auto is_hit = [&](std::uint32_t id){ return hit.count(id) != 0; };

    CoverageSummary s;
    std::size_t cases = 0, cases_hit = 0;
    for (const auto& p : plan.points) {
        if (p.kind == PointKind::Statement) { ++s.statements; if (is_hit(p.id)) ++s.statements_hit; }
        else if (p.kind == PointKind::Case) { ++cases; if (is_hit(p.id)) ++cases_hit; }
    }
    // Decisions: both outcomes observed. Branches: each individual outcome + each case.
    for (const auto& d : plan.decisions) {
        ++s.decisions;
        const bool t = is_hit(d.true_id), f = is_hit(d.false_id);
        if (t && f) ++s.decisions_hit;
        s.branches += 2; s.branches_hit += (t ? 1u : 0u) + (f ? 1u : 0u);
    }
    s.branches += cases; s.branches_hit += cases_hit;
    // Cases also count as coverable statements for statement %.
    s.statements += cases; s.statements_hit += cases_hit;
    for (const auto& c : plan.conditions) {
        ++s.conditions;
        if (is_hit(c.true_id) && is_hit(c.false_id)) ++s.conditions_hit;
    }
    return s;
}

}  // namespace cdi::coverage
