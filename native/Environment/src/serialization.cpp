// environment/serialization.cpp - the versioned Environment Model wire format.
//
// FORMAT (self-contained, so the Environment module depends on nothing): a line-oriented, tab-
// separated, count-prefixed encoding. The first line is "CDIENV<TAB><version>". Each section starts
// with "<NAME><TAB><count>" and is followed by exactly <count> records; sub-records (properties,
// scenario steps, fixture members) are count-prefixed by their parent. Every field is escaped so a
// value may contain tabs, newlines or backslashes. The reader consumes by count (no type sniffing),
// which makes the round-trip exact and malformed input detectable.

#include "environment/environment_model.h"

#include <sstream>
#include <string>
#include <vector>

namespace cdi::environment {
namespace {

std::string esc(const std::string& s) {
    std::string o; o.reserve(s.size());
    for (char c : s) {
        switch (c) {
            case '\\': o += "\\\\"; break;
            case '\t': o += "\\t";  break;
            case '\n': o += "\\n";  break;
            case '\r': o += "\\r";  break;
            default:   o += c;      break;
        }
    }
    return o;
}
std::string unesc(const std::string& s) {
    std::string o; o.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            switch (s[++i]) {
                case '\\': o += '\\'; break;
                case 't':  o += '\t'; break;
                case 'n':  o += '\n'; break;
                case 'r':  o += '\r'; break;
                default:   o += s[i]; break;
            }
        } else {
            o += s[i];
        }
    }
    return o;
}

// A line writer that joins escaped fields with tabs.
struct Writer {
    std::string out;
    template <class... F> void line(const F&... fields) {
        const std::string parts[] = { esc(to_str(fields))... };
        for (std::size_t i = 0; i < sizeof...(fields); ++i) { if (i) out += '\t'; out += parts[i]; }
        out += '\n';
    }
    static std::string to_str(const std::string& s) { return s; }
    static std::string to_str(const char* s) { return s; }
    static std::string to_str(int v) { return std::to_string(v); }
    static std::string to_str(std::size_t v) { return std::to_string(v); }
};

// A line reader: splits by tab, unescapes; tracks failure.
struct Reader {
    std::vector<std::string> lines;
    std::size_t pos = 0;
    bool ok = true;
    explicit Reader(const std::string& text) {
        std::string cur;
        for (char c : text) { if (c == '\n') { lines.push_back(cur); cur.clear(); } else cur += c; }
        if (!cur.empty()) lines.push_back(cur);
    }
    std::vector<std::string> next() {
        std::vector<std::string> f;
        if (pos >= lines.size()) { ok = false; return f; }
        const std::string& ln = lines[pos++];
        std::string cur;
        for (char c : ln) { if (c == '\t') { f.push_back(unesc(cur)); cur.clear(); } else cur += c; }
        f.push_back(unesc(cur));
        return f;
    }
    int count_line(const char* expect_name) {
        auto f = next();
        if (!ok || f.size() < 2 || f[0] != expect_name) { ok = false; return 0; }
        try { return std::stoi(f[1]); } catch (...) { ok = false; return 0; }
    }
    static int to_int(const std::string& s) { try { return std::stoi(s); } catch (...) { return 0; } }
};

}  // namespace

std::string serialize(const EnvironmentModel& m) {
    Writer w;
    w.line("CDIENV", EnvironmentModel::kSchemaVersion);

    w.line("OBJECTS", m.object_count());
    for (const auto& o : m.objects()) {
        w.line(o.id, o.type_name, o.instance_name, o.properties.size());
        for (const auto& p : o.properties) w.line(p.key, p.value);
    }
    w.line("RELATIONS", m.relationships.size());
    for (const auto& r : m.relationships) w.line(r.from_id, r.kind, r.to_id);

    w.line("SETUP", m.setup_actions.size());
    for (const auto& a : m.setup_actions) w.line(a.order, a.kind, a.target_id, a.expression);
    w.line("TEARDOWN", m.teardown_actions.size());
    for (const auto& a : m.teardown_actions) w.line(a.order, a.kind, a.target_id, a.expression);

    w.line("SCENARIOS", m.scenarios.size());
    for (const auto& s : m.scenarios) {
        w.line(s.id, s.name, s.steps.size());
        for (const auto& st : s.steps) w.line(st.order, st.action_ref);
    }
    w.line("FIXTURES", m.fixtures.size());
    for (const auto& f : m.fixtures) {
        w.line(f.id, f.name, f.object_ids.size(), f.setup_orders.size(), f.teardown_orders.size());
        for (const auto& oid : f.object_ids)  w.line(oid);
        for (int ord : f.setup_orders)        w.line(ord);
        for (int ord : f.teardown_orders)     w.line(ord);
    }
    return w.out;
}

bool deserialize(const std::string& text, EnvironmentModel& out) {
    out = EnvironmentModel{};
    Reader r(text);

    auto hdr = r.next();
    if (!r.ok || hdr.size() < 2 || hdr[0] != "CDIENV" || Reader::to_int(hdr[1]) != EnvironmentModel::kSchemaVersion)
        return false;

    int nObj = r.count_line("OBJECTS");
    for (int i = 0; i < nObj && r.ok; ++i) {
        auto f = r.next(); if (!r.ok || f.size() < 4) return false;
        ObjectInstance o; o.id = f[0]; o.type_name = f[1]; o.instance_name = f[2];
        int np = Reader::to_int(f[3]);
        for (int j = 0; j < np && r.ok; ++j) {
            auto pf = r.next(); if (!r.ok || pf.size() < 2) return false;
            o.properties.push_back({pf[0], pf[1]});
        }
        out.add_object(std::move(o));
    }

    int nRel = r.count_line("RELATIONS");
    for (int i = 0; i < nRel && r.ok; ++i) {
        auto f = r.next(); if (!r.ok || f.size() < 3) return false;
        out.relationships.push_back({f[0], f[1], f[2]});
    }

    auto read_actions = [&](const char* name, std::vector<EnvAction>& dst) {
        int n = r.count_line(name);
        for (int i = 0; i < n && r.ok; ++i) {
            auto f = r.next(); if (!r.ok || f.size() < 4) { r.ok = false; return; }
            dst.push_back({Reader::to_int(f[0]), f[1], f[2], f[3]});
        }
    };
    read_actions("SETUP", out.setup_actions);
    read_actions("TEARDOWN", out.teardown_actions);
    if (!r.ok) return false;

    int nScn = r.count_line("SCENARIOS");
    for (int i = 0; i < nScn && r.ok; ++i) {
        auto f = r.next(); if (!r.ok || f.size() < 3) return false;
        Scenario s; s.id = f[0]; s.name = f[1]; int ns = Reader::to_int(f[2]);
        for (int j = 0; j < ns && r.ok; ++j) {
            auto sf = r.next(); if (!r.ok || sf.size() < 2) return false;
            s.steps.push_back({Reader::to_int(sf[0]), sf[1]});
        }
        out.scenarios.push_back(std::move(s));
    }

    int nFix = r.count_line("FIXTURES");
    for (int i = 0; i < nFix && r.ok; ++i) {
        auto f = r.next(); if (!r.ok || f.size() < 5) return false;
        Fixture fx; fx.id = f[0]; fx.name = f[1];
        int no = Reader::to_int(f[2]), nsu = Reader::to_int(f[3]), ntd = Reader::to_int(f[4]);
        for (int j = 0; j < no  && r.ok; ++j) { auto x = r.next(); if (!r.ok) return false; fx.object_ids.push_back(x[0]); }
        for (int j = 0; j < nsu && r.ok; ++j) { auto x = r.next(); if (!r.ok) return false; fx.setup_orders.push_back(Reader::to_int(x[0])); }
        for (int j = 0; j < ntd && r.ok; ++j) { auto x = r.next(); if (!r.ok) return false; fx.teardown_orders.push_back(Reader::to_int(x[0])); }
        out.fixtures.push_back(std::move(fx));
    }

    if (!r.ok) { out = EnvironmentModel{}; return false; }
    return true;
}

}  // namespace cdi::environment
