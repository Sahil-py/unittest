#include "coverage/instrumentor.h"

#include <algorithm>

namespace cdi::coverage {

using frontend::Stmt;
using frontend::StmtKind;

const char* to_string(PointKind k) noexcept {
    switch (k) {
        case PointKind::Statement:      return "statement";
        case PointKind::DecisionTrue:   return "decision-true";
        case PointKind::DecisionFalse:  return "decision-false";
        case PointKind::ConditionTrue:  return "condition-true";
        case PointKind::ConditionFalse: return "condition-false";
        case PointKind::Case:           return "case";
    }
    return "?";
}

namespace {

struct Edit { std::uint32_t offset; int seq; std::string text; };

// Scan helpers over the raw CUT source. Minimal string/char skipping so parens inside literals
// are not miscounted.
std::size_t skip_literal(std::string_view s, std::size_t i) {
    char q = s[i]; ++i;
    while (i < s.size()) {
        if (s[i] == '\\') { i += 2; continue; }
        if (s[i] == q) return i + 1;
        ++i;
    }
    return i;
}

// From `from`, find the first '(' then its matching ')'. Returns true with lp/rp set.
bool find_parens(std::string_view s, std::size_t from, std::size_t& lp, std::size_t& rp) {
    std::size_t i = from;
    while (i < s.size() && s[i] != '(') {
        if (s[i] == ';' || s[i] == '{') return false;   // no condition here
        ++i;
    }
    if (i >= s.size()) return false;
    lp = i;
    int depth = 0;
    for (; i < s.size(); ++i) {
        char c = s[i];
        if (c == '"' || c == '\'') { i = skip_literal(s, i) - 1; continue; }
        if (c == '(') ++depth;
        else if (c == ')') { if (--depth == 0) { rp = i; return true; } }
    }
    return false;
}

// Split [a,b) into atoms on top-level && / || (paren depth 0). Returns atom [start,end) spans.
std::vector<std::pair<std::size_t, std::size_t>> split_atoms(std::string_view s, std::size_t a, std::size_t b) {
    std::vector<std::pair<std::size_t, std::size_t>> atoms;
    int depth = 0; std::size_t start = a;
    for (std::size_t i = a; i < b; ++i) {
        char c = s[i];
        if (c == '"' || c == '\'') { i = skip_literal(s, i) - 1; continue; }
        if (c == '(') ++depth;
        else if (c == ')') --depth;
        else if (depth == 0 && i + 1 < b && ((c=='&'&&s[i+1]=='&') || (c=='|'&&s[i+1]=='|'))) {
            atoms.emplace_back(start, i); start = i + 2; ++i;
        }
    }
    atoms.emplace_back(start, b);
    return atoms;
}

struct Ctx {
    std::string_view src;
    const frontend::SourceManager& sm;
    core::FileId file;
    CoveragePlan& plan;
    std::vector<Edit>& edits;
    int seq = 0;

    std::uint32_t line_of(std::uint32_t off) { return sm.line_col(file, off).line; }
    void insert(std::uint32_t off, std::string t) { edits.push_back({off, seq++, std::move(t)}); }

    void stmt_probe(std::uint32_t off) {
        std::uint32_t id = plan.alloc();
        plan.points.push_back({id, PointKind::Statement, line_of(off), "stmt"});
        insert(off, "cdi_cov_mark(" + std::to_string(id) + "); ");
    }

    // Wrap a control condition found by paren-matching from `kw_off`. `for_cond` scopes to the
    // middle clause of a for-header.
    void decision(std::uint32_t kw_off, bool for_cond) {
        std::size_t lp, rp;
        if (!find_parens(src, kw_off, lp, rp)) return;
        std::size_t ca = lp + 1, cb = rp;
        if (for_cond) {
            // condition = between the 1st and 2nd ';' inside the parens (depth 1).
            int depth = 0; std::size_t s1 = std::string::npos, s2 = std::string::npos;
            for (std::size_t i = lp; i < rp; ++i) {
                char c = src[i];
                if (c == '"' || c == '\'') { i = skip_literal(src, i) - 1; continue; }
                if (c == '(') ++depth; else if (c == ')') --depth;
                else if (c == ';' && depth == 1) { if (s1 == std::string::npos) s1 = i; else { s2 = i; break; } }
            }
            if (s1 == std::string::npos || s2 == std::string::npos || s2 <= s1 + 1) return;
            ca = s1 + 1; cb = s2;
        }
        if (cb <= ca) return;

        std::uint32_t dt = plan.alloc(), df = plan.alloc();
        std::string cond_text(src.substr(ca, cb - ca));
        plan.decisions.push_back({dt, df, line_of((std::uint32_t)ca), cond_text});
        plan.points.push_back({dt, PointKind::DecisionTrue, line_of((std::uint32_t)ca), "decision"});
        plan.points.push_back({df, PointKind::DecisionFalse, line_of((std::uint32_t)ca), "decision"});
        insert((std::uint32_t)ca, "cdi_dec(" + std::to_string(dt) + "," + std::to_string(df) + ",(");
        insert((std::uint32_t)cb, "))");

        // Condition coverage for compound decisions.
        auto atoms = split_atoms(src, ca, cb);
        if (atoms.size() >= 2) {
            for (auto [a, b] : atoms) {
                std::uint32_t ct = plan.alloc(), cf = plan.alloc();
                plan.conditions.push_back({ct, cf, line_of((std::uint32_t)a)});
                plan.points.push_back({ct, PointKind::ConditionTrue, line_of((std::uint32_t)a), "cond"});
                plan.points.push_back({cf, PointKind::ConditionFalse, line_of((std::uint32_t)a), "cond"});
                insert((std::uint32_t)a, "cdi_cond(" + std::to_string(ct) + "," + std::to_string(cf) + ",(");
                insert((std::uint32_t)b, "))");
            }
        }
    }

    // A probe may only be spliced at an offset that belongs to THE FILE BEING INSTRUMENTED.
    //
    // Statements reached through a macro carry spans into the header the macro was DEFINED in, not
    // into the CUT. Their byte offsets are meaningless here, and splicing at them lands wherever
    // the byte count happens to reach - on FreeRTOS queue.c that produced
    //
    //     int8_t * pcHead;  cdi_cov_mark(18);  /**< ... storage arcdi_cov_mark(40); ea. */
    //
    // i.e. probes inside comments and struct fields, so the harness would not compile. Small
    // single-file fixtures have no foreign spans, which is why this went unnoticed.
    //
    // Skipping them is correct, not merely safe: code that does not exist in this file cannot be
    // instrumented in this file, and it must not be counted in the denominator either.
    [[nodiscard]] bool in_target_file(const Stmt* s) const {
        return s != nullptr && s->span.file == file;
    }

    void walk(const Stmt* s) {
        if (!s) return;
        if (!in_target_file(s)) return;
        switch (s->kind) {
            case StmtKind::Compound:
                // Guarded per ITEM: a compound block in this file can still contain a
                // macro-expanded statement whose span points elsewhere.
                for (const Stmt* it : s->body) {
                    if (!in_target_file(it)) continue;
                    stmt_probe(it->span.byte_start);
                    walk(it);
                }
                return;
            case StmtKind::If:
                decision(s->span.byte_start, false);
                walk(s->then_s); walk(s->else_s);
                return;
            case StmtKind::While:
            case StmtKind::DoWhile:
                decision(s->span.byte_start, false);
                walk(s->then_s);
                return;
            case StmtKind::For:
                decision(s->span.byte_start, true);
                walk(s->then_s);
                return;
            case StmtKind::Switch:
                walk(s->then_s);
                return;
            case StmtKind::Case:
            case StmtKind::Default: {
                std::uint32_t id = plan.alloc();
                plan.points.push_back({id, PointKind::Case, line_of(s->span.byte_start), "case"});
                if (s->then_s) insert(s->then_s->span.byte_start, "cdi_cov_mark(" + std::to_string(id) + "); ");
                walk(s->then_s);
                return;
            }
            case StmtKind::Label:
                walk(s->then_s);
                return;
            default:
                return;
        }
    }
};

std::string apply(std::string_view src, std::vector<Edit>& edits) {
    std::stable_sort(edits.begin(), edits.end(),
        [](const Edit& a, const Edit& b){ return a.offset != b.offset ? a.offset < b.offset : a.seq < b.seq; });
    std::string out;
    out.reserve(src.size() + edits.size() * 24);
    std::size_t prev = 0;
    for (const Edit& e : edits) {
        std::size_t off = std::min<std::size_t>(e.offset, src.size());
        if (off > prev) { out.append(src.substr(prev, off - prev)); prev = off; }
        out += e.text;
    }
    out.append(src.substr(prev));
    return out;
}

}  // namespace

std::string Instrumentor::instrument(std::string_view cut_source, const Stmt* body,
                                     const frontend::SourceManager& sm, core::FileId file,
                                     CoveragePlan& plan) {
    std::vector<Edit> edits;
    Ctx ctx{cut_source, sm, file, plan, edits};
    ctx.walk(body);
    return apply(cut_source, edits);
}

}  // namespace cdi::coverage
