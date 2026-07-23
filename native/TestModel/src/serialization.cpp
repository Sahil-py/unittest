#include "testmodel/serialization.h"

#include "testmodel/json.h"

namespace cdi::testmodel {

using json::Value;

const char* to_string(ExecutionRecord::Result r) noexcept {
    switch (r) {
        case ExecutionRecord::Result::Unknown: return "unknown";
        case ExecutionRecord::Result::Pass:    return "pass";
        case ExecutionRecord::Result::Fail:    return "fail";
        case ExecutionRecord::Result::Error:   return "error";
        case ExecutionRecord::Result::Crash:   return "crash";
        case ExecutionRecord::Result::Skipped: return "skipped";   // WI-17
    }
    return "unknown";
}
const char* to_string(TestCase::Origin o) noexcept {
    switch (o) {
        case TestCase::Origin::Generated: return "generated";
        case TestCase::Origin::Edited:    return "edited";
        case TestCase::Origin::Manual:    return "manual";
    }
    return "generated";
}
const char* to_string(OracleSpec::Class c) noexcept {
    switch (c) {
        case OracleSpec::Class::Automatic:    return "automatic";
        case OracleSpec::Class::StubDriven:   return "stub-driven";
        case OracleSpec::Class::UserRequired: return "user-required";
        case OracleSpec::Class::Unknown:      return "unknown";
    }
    return "unknown";
}
const char* to_string(OracleSpec::Kind k) noexcept {
    switch (k) {
        case OracleSpec::Kind::None:          return "none";
        case OracleSpec::Kind::Golden:        return "golden";
        case OracleSpec::Kind::User:          return "user";
        case OracleSpec::Kind::Specification: return "specification";
    }
    return "none";
}

namespace {

// Unknown spellings fall back to Generated, never to a user-owned value: mis-reading a string
// must not make the engine believe a test is user-owned and stop regenerating it forever.
TestCase::Origin origin_from(std::string_view s) {
    if (s == "edited") return TestCase::Origin::Edited;
    if (s == "manual") return TestCase::Origin::Manual;
    return TestCase::Origin::Generated;
}
OracleSpec::Class oracle_class_from(std::string_view s) {
    if (s == "automatic")    return OracleSpec::Class::Automatic;
    if (s == "stub-driven")  return OracleSpec::Class::StubDriven;
    if (s == "user-required")return OracleSpec::Class::UserRequired;
    return OracleSpec::Class::Unknown;
}
OracleSpec::Kind oracle_kind_from(std::string_view s) {
    if (s == "golden")        return OracleSpec::Kind::Golden;
    if (s == "user")          return OracleSpec::Kind::User;
    if (s == "specification") return OracleSpec::Kind::Specification;
    return OracleSpec::Kind::None;
}
ExecutionRecord::Result result_from(std::string_view s) {
    if (s == "pass")    return ExecutionRecord::Result::Pass;
    if (s == "fail")    return ExecutionRecord::Result::Fail;
    if (s == "error")   return ExecutionRecord::Result::Error;
    if (s == "crash")   return ExecutionRecord::Result::Crash;
    if (s == "skipped") return ExecutionRecord::Result::Skipped;   // WI-17
    return ExecutionRecord::Result::Unknown;
}

Value inputs_json(const std::vector<InputValue>& in) {
    Value a = Value::make_array();
    for (const auto& iv : in) {
        Value o = Value::make_object();
        o.set("kind", Value::of(iv.kind == InputValue::Kind::Global ? "global" : "parameter"));
        o.set("target", Value::of(iv.target));
        o.set("type", Value::of(iv.type_text));
        o.set("value", Value::of(iv.value));
        a.push(std::move(o));
    }
    return a;
}
Value stubs_json(const std::vector<StubConfig>& st) {
    Value a = Value::make_array();
    for (const auto& s : st) {
        Value o = Value::make_object();
        o.set("name", Value::of(s.name));
        o.set("configure_return", Value::of(s.configure_return));
        o.set("return_value", Value::of(s.return_value));
        o.set("expect_called", Value::of(s.expect_called));
        o.set("expected_call_count", Value::of(s.expected_call_count));
        // M5 Rich SmartStubs (additive): emitted ONLY when non-default, so a plain stub config serialises
        // byte-identically to pre-M5.
        if (!s.return_sequence.empty()) {
            Value seq = Value::make_array();
            for (long long v : s.return_sequence) seq.push(Value::of(v));
            o.set("return_sequence", std::move(seq));
        }
        if (!s.arg_rules.empty()) {
            Value ar = Value::make_array();
            for (const auto& r : s.arg_rules) {
                Value ro = Value::make_object();
                ro.set("arg_index", Value::of(static_cast<long long>(r.arg_index)));
                ro.set("arg_value", Value::of(r.arg_value));
                ro.set("return_value", Value::of(r.return_value));
                ar.push(std::move(ro));
            }
            o.set("arg_rules", std::move(ar));
        }
        if (s.has_min_calls) { o.set("has_min_calls", Value::of(true)); o.set("min_calls", Value::of(s.min_calls)); }
        if (s.has_max_calls) { o.set("has_max_calls", Value::of(true)); o.set("max_calls", Value::of(s.max_calls)); }
        a.push(std::move(o));
    }
    return a;
}
Value oracle_json(const OracleSpec& o) {
    Value j = Value::make_object();
    j.set("classification", Value::of(to_string(o.classification)));
    j.set("kind", Value::of(to_string(o.kind)));
    j.set("reason", Value::of(o.reason));
    j.set("has_expected_return", Value::of(o.has_expected_return));
    j.set("expected_return", Value::of(o.expected_return));
    Value g = Value::make_array();
    for (const auto& [n, v] : o.expected_globals) {
        Value go = Value::make_object(); go.set("name", Value::of(n)); go.set("value", Value::of(v));
        g.push(std::move(go));
    }
    j.set("expected_globals", std::move(g));
    j.set("user_expression", Value::of(o.user_expression));
    return j;
}
Value strings_json(const std::vector<std::string>& v) {
    Value a = Value::make_array(); for (const auto& s : v) a.push(Value::of(s)); return a;
}

Value case_json(const TestCase& c) {
    Value o = Value::make_object();
    o.set("id", Value::of(c.id));
    o.set("name", Value::of(c.name));
    o.set("cut", Value::of(c.cut));
    o.set("category", Value::of(c.category));
    // v3 identity. Always emitted (like `units`) so the field's absence in a file means "v2", not
    // "computed and empty" - a reader must be able to tell those apart.
    o.set("stable_key", Value::of(c.stable_key));
    o.set("uid", Value::of(c.uid));
    o.set("origin", Value::of(to_string(c.origin)));
    // WI-04: sorted+unique, so the document is byte-stable between semantically identical runs -
    // a diff is how a user reviews what changed, and unstable ordering makes that unreadable.
    o.set("edited_fields", strings_json(c.edited_fields));
    o.set("enabled", Value::of(c.enabled));   // WI-17
    o.set("inputs", inputs_json(c.inputs));
    o.set("stubs", stubs_json(c.stubs));
    o.set("oracle", oracle_json(c.oracle));
    o.set("requirement_links", strings_json(c.requirement_links));
    o.set("requirement_ids", strings_json(c.requirement_ids));
    o.set("justification", Value::of(c.justification));
    o.set("last_result", Value::of(to_string(c.last_result)));
    Value cov = Value::make_array();                 // M13: coverage point ids this test hit
    for (std::uint32_t id : c.coverage.covered_blocks) cov.push(Value::of((long long)id));
    o.set("coverage_blocks", std::move(cov));
    Value hist = Value::make_array();
    for (const auto& h : c.history) {
        Value ho = Value::make_object();
        ho.set("backend", Value::of(h.backend));
        ho.set("timestamp", Value::of(h.timestamp));
        ho.set("result", Value::of(to_string(h.result)));
        ho.set("has_actual_return", Value::of(h.has_actual_return));
        ho.set("actual_return", Value::of(h.actual_return));
        ho.set("detail", Value::of(h.detail));
        ho.set("run_id", Value::of(h.run_id));
        ho.set("is_regression", Value::of(h.is_regression));
        Value md = Value::make_array();
        for (const auto& [k, v] : h.metadata) {
            Value mo = Value::make_object(); mo.set("key", Value::of(k)); mo.set("value", Value::of(v));
            md.push(std::move(mo));
        }
        ho.set("metadata", std::move(md));
        hist.push(std::move(ho));
    }
    o.set("history", std::move(hist));
    // M5 Rich SmartStubs: cross-stub expected order (additive; emitted only when present).
    if (!c.expected_call_order.empty()) o.set("expected_call_order", strings_json(c.expected_call_order));
    return o;
}

void read_case(const Value& o, TestCase& c) {
    c.id = static_cast<int>(o.int_at("id"));
    c.name = o.str_at("name");
    c.cut = o.str_at("cut");
    c.category = o.str_at("category");
    // Absent on a v2 document -> empty. The case then has no content key until it is regenerated,
    // and every consumer must fall back to input matching for it. Read leniently on purpose.
    c.stable_key = o.str_at("stable_key");
    c.uid = o.str_at("uid");
    // Absent (v2) -> "" -> Generated. Correct: every case in a v2 document WAS engine-generated,
    // and defaulting the other way would freeze them against all future regeneration.
    c.origin = origin_from(o.str_at("origin"));
    // Absent on a v2 document -> no recorded edits, which is correct: nothing in one was edited
    // through a mechanism that could have recorded it.
    c.edited_fields.clear();
    if (const Value* ef = o.find("edited_fields"); ef && ef->is_array())
        for (const auto& e : ef->elems()) c.mark_edited(e.as_str());
    // Absent (older document) -> ENABLED. A test that predates the flag was always run, and
    // defaulting to disabled would silently switch off an entire existing suite.
    c.enabled = o.find("enabled") ? o.bool_at("enabled") : true;
    if (const Value* in = o.find("inputs"); in && in->is_array())
        for (const auto& e : in->elems()) {
            InputValue iv;
            iv.kind = e.str_at("kind") == "global" ? InputValue::Kind::Global : InputValue::Kind::Parameter;
            iv.target = e.str_at("target"); iv.type_text = e.str_at("type"); iv.value = e.str_at("value");
            c.inputs.push_back(std::move(iv));
        }
    if (const Value* st = o.find("stubs"); st && st->is_array())
        for (const auto& e : st->elems()) {
            StubConfig s;
            s.name = e.str_at("name");
            s.configure_return = e.bool_at("configure_return");
            s.return_value = e.int_at("return_value");
            s.expect_called = e.bool_at("expect_called");
            s.expected_call_count = e.int_at("expected_call_count");
            // M5 rich fields (additive; absent in older documents -> default).
            if (const Value* seq = e.find("return_sequence"); seq && seq->is_array())
                for (const auto& v : seq->elems()) s.return_sequence.push_back(v.as_int());
            if (const Value* ar = e.find("arg_rules"); ar && ar->is_array())
                for (const auto& r : ar->elems())
                    s.arg_rules.push_back(StubConfig::ArgRule{static_cast<int>(r.int_at("arg_index")),
                                                             r.int_at("arg_value"), r.int_at("return_value")});
            s.has_min_calls = e.bool_at("has_min_calls"); s.min_calls = e.int_at("min_calls");
            s.has_max_calls = e.bool_at("has_max_calls"); s.max_calls = e.int_at("max_calls");
            c.stubs.push_back(std::move(s));
        }
    if (const Value* orc = o.find("oracle")) {
        c.oracle.classification = oracle_class_from(orc->str_at("classification"));
        c.oracle.kind = oracle_kind_from(orc->str_at("kind"));
        c.oracle.reason = orc->str_at("reason");
        c.oracle.has_expected_return = orc->bool_at("has_expected_return");
        c.oracle.expected_return = orc->int_at("expected_return");
        c.oracle.user_expression = orc->str_at("user_expression");
        if (const Value* g = orc->find("expected_globals"); g && g->is_array())
            for (const auto& e : g->elems())
                c.oracle.expected_globals.emplace_back(e.str_at("name"), e.int_at("value"));
    }
    if (const Value* rl = o.find("requirement_links"); rl && rl->is_array())
        for (const auto& e : rl->elems()) c.requirement_links.push_back(e.as_str());
    if (const Value* ri = o.find("requirement_ids"); ri && ri->is_array())
        for (const auto& e : ri->elems()) c.requirement_ids.push_back(e.as_str());
    c.justification = o.str_at("justification");
    c.last_result = result_from(o.str_at("last_result"));
    if (const Value* eo = o.find("expected_call_order"); eo && eo->is_array())
        for (const auto& e : eo->elems()) c.expected_call_order.push_back(e.as_str());
    if (const Value* cb = o.find("coverage_blocks"); cb && cb->is_array())
        for (const auto& e : cb->elems()) c.coverage.covered_blocks.push_back(static_cast<std::uint32_t>(e.as_int()));
    if (const Value* h = o.find("history"); h && h->is_array())
        for (const auto& e : h->elems()) {
            ExecutionRecord rec;
            rec.backend = e.str_at("backend"); rec.timestamp = e.str_at("timestamp");
            rec.result = result_from(e.str_at("result"));
            rec.has_actual_return = e.bool_at("has_actual_return");
            rec.actual_return = e.int_at("actual_return");
            rec.detail = e.str_at("detail");
            rec.run_id = e.str_at("run_id");
            rec.is_regression = e.bool_at("is_regression");
            if (const Value* md = e.find("metadata"); md && md->is_array())
                for (const auto& m : md->elems())
                    rec.metadata.emplace_back(m.str_at("key"), m.str_at("value"));
            c.history.push_back(std::move(rec));
        }
}

// Forward-migrate a parsed document to kCurrentSchemaVersion. Each step is additive and total.
void migrate(Value& doc) {
    long long v = doc.int_at("schema_version", 0);
    // v0 -> v1: the first versioned schema. A pre-versioned document (no field / v0) is treated
    //           as v1-shaped with defaults; nothing to rewrite.
    // v1 -> v2: M16 additive fields (requirements[], requirement_ids[], coverage_plan,
    //           ExecutionRecord.run_id/is_regression/metadata). Every new field defaults on read,
    //           so a v1 document needs NO rewrite - the readers below supply defaults. This step
    //           is intentionally a no-op; it exists to document the additive transition.
    // Future NON-additive steps (rename/retype) would rewrite fields here and bump v.
    (void)v;
}

}  // namespace

Value params_json(const std::vector<ParamSig>& ps) {
    Value a = Value::make_array();
    for (const auto& p : ps) { Value o = Value::make_object();
        o.set("name", Value::of(p.name)); o.set("type", Value::of(p.type_text));
        if (!p.decl.empty()) o.set("decl", Value::of(p.decl));
        // WI-08: only written when set (pointer-to-struct), so documents for other shapes are byte-identical.
        if (!p.pointee_type_text.empty()) o.set("pointee_type", Value::of(p.pointee_type_text));
        a.push(std::move(o)); }
    return a;
}
void read_params(const Value& a, std::vector<ParamSig>& out) {
    if (!a.is_array()) return;
    // `decl` is additive; absent in older documents -> str_at yields "" and the renderer falls
    // back to name-less rendering only for those, which no live path produces.
    for (const auto& e : a.elems())
        // Absent "pointee_type" -> empty, which is exactly the pre-WI-08 behaviour, so an older
        // document loads with member-driving simply unavailable rather than mis-rendered.
        out.push_back(ParamSig{e.str_at("name"), e.str_at("type"), e.str_at("decl"),
                               e.str_at("pointee_type")});
}
Value cuts_json(const std::vector<CutInfo>& cuts) {
    Value a = Value::make_array();
    for (const auto& c : cuts) { Value o = Value::make_object();
        o.set("name", Value::of(c.name));
        o.set("return_type", Value::of(c.return_type_text));
        o.set("returns_void", Value::of(c.returns_void));
        o.set("returns_scalar", Value::of(c.returns_scalar));
        o.set("params", params_json(c.params));
        o.set("output_globals", params_json(c.output_globals));
        o.set("source", Value::of(c.source));
        a.push(std::move(o)); }
    return a;
}
Value stubsigs_json(const std::vector<StubSig>& ss) {
    Value a = Value::make_array();
    for (const auto& s : ss) { Value o = Value::make_object();
        o.set("name", Value::of(s.name));
        o.set("return_type", Value::of(s.return_type_text));
        o.set("returns_void", Value::of(s.returns_void));
        o.set("returns_scalar", Value::of(s.returns_scalar));
        o.set("params", params_json(s.params));
        a.push(std::move(o)); }
    return a;
}

Value requirements_json(const std::vector<RequirementSpec>& rs) {
    Value a = Value::make_array();
    for (const auto& r : rs) {
        Value o = Value::make_object();
        o.set("id", Value::of(r.id));
        o.set("text", Value::of(r.text));
        o.set("source", Value::of(r.source));
        o.set("importance", Value::of(r.importance));
        o.set("asil", Value::of(r.asil));
        o.set("status", Value::of(r.status));
        o.set("external_key", Value::of(r.external_key));
        a.push(std::move(o));
    }
    return a;
}
void read_requirements(const Value& a, std::vector<RequirementSpec>& out) {
    if (!a.is_array()) return;
    for (const auto& e : a.elems())
        out.push_back(RequirementSpec{e.str_at("id"), e.str_at("text"), e.str_at("source"),
                                      e.str_at("importance"), e.str_at("asil"), e.str_at("status"),
                                      e.str_at("external_key")});
}
Value coverage_plan_json(const CoveragePlanData& cp) {
    Value o = Value::make_object();
    Value pts = Value::make_array();
    for (const auto& p : cp.points) {
        Value po = Value::make_object();
        po.set("id", Value::of((long long)p.id)); po.set("kind", Value::of(p.kind));
        po.set("line", Value::of((long long)p.line)); po.set("text", Value::of(p.text));
        pts.push(std::move(po));
    }
    o.set("points", std::move(pts));
    Value decs = Value::make_array();
    for (const auto& d : cp.decisions) {
        Value dobj = Value::make_object();
        dobj.set("true_id", Value::of((long long)d.true_id));
        dobj.set("false_id", Value::of((long long)d.false_id));
        dobj.set("line", Value::of((long long)d.line));
        dobj.set("condition", Value::of(d.condition));
        decs.push(std::move(dobj));
    }
    o.set("decisions", std::move(decs));
    Value conds = Value::make_array();
    for (const auto& c : cp.conditions) {
        Value cobj = Value::make_object();
        cobj.set("true_id", Value::of((long long)c.true_id));
        cobj.set("false_id", Value::of((long long)c.false_id));
        cobj.set("line", Value::of((long long)c.line));
        conds.push(std::move(cobj));
    }
    o.set("conditions", std::move(conds));
    return o;
}
void read_coverage_plan(const Value& o, CoveragePlanData& cp) {
    if (const Value* pts = o.find("points"); pts && pts->is_array())
        for (const auto& e : pts->elems())
            cp.points.push_back(CoveragePointDef{static_cast<std::uint32_t>(e.int_at("id")),
                e.str_at("kind"), static_cast<std::uint32_t>(e.int_at("line")), e.str_at("text")});
    if (const Value* decs = o.find("decisions"); decs && decs->is_array())
        for (const auto& e : decs->elems())
            cp.decisions.push_back(CoverageDecisionDef{static_cast<std::uint32_t>(e.int_at("true_id")),
                static_cast<std::uint32_t>(e.int_at("false_id")),
                static_cast<std::uint32_t>(e.int_at("line")), e.str_at("condition")});
    if (const Value* conds = o.find("conditions"); conds && conds->is_array())
        for (const auto& e : conds->elems())
            cp.conditions.push_back(CoverageConditionDef{static_cast<std::uint32_t>(e.int_at("true_id")),
                static_cast<std::uint32_t>(e.int_at("false_id")),
                static_cast<std::uint32_t>(e.int_at("line"))});
}

std::string serialize(const TestProject& p) {
    Value doc = Value::make_object();
    doc.set("schema_version", Value::of(p.schema_version));
    doc.set("name", Value::of(p.name));
    doc.set("profile_id", Value::of(p.profile_id));
    doc.set("source_unit", Value::of(p.source_unit));
    doc.set("cuts", cuts_json(p.cuts));
    doc.set("stub_sigs", stubsigs_json(p.stub_sigs));
    doc.set("extern_globals", params_json(p.extern_globals));
    doc.set("coverage_enabled", Value::of(p.coverage_enabled));
    if (p.rich_stubs_enabled) doc.set("rich_stubs_enabled", Value::of(true));   // M5 (additive; only when set)
    if (p.data_driven_config) doc.set("data_driven_config", Value::of(true));   // M6 (additive; only when set)
    doc.set("requirements", requirements_json(p.requirements));
    doc.set("coverage_plan", coverage_plan_json(p.coverage_plan));
    Value cases = Value::make_array();
    for (const auto& c : p.cases) cases.push(case_json(c));
    doc.set("cases", std::move(cases));
    // EM1: embed the environment ONLY when present, so an empty environment (always, in EM1) leaves
    // the serialized project byte-for-byte identical. Stored as the Environment module's own
    // versioned text, keeping the two serializers independent.
    if (!p.environment.empty())
        doc.set("environment", Value::of(environment::serialize(p.environment)));
    return doc.dump(2);
}

bool deserialize(std::string_view text, TestProject& out, std::string& error) {
    Value doc = json::parse(text, error);
    if (!error.empty() || !doc.is_object()) { if (error.empty()) error = "not a JSON object"; return false; }
    migrate(doc);
    out = TestProject{};
    out.schema_version = kCurrentSchemaVersion;   // after migration
    out.name = doc.str_at("name");
    out.profile_id = doc.str_at("profile_id");
    out.source_unit = doc.str_at("source_unit");
    if (const Value* cu = doc.find("cuts"); cu && cu->is_array())
        for (const auto& e : cu->elems()) {
            CutInfo ci;
            ci.name = e.str_at("name"); ci.return_type_text = e.str_at("return_type");
            ci.returns_void = e.bool_at("returns_void"); ci.returns_scalar = e.bool_at("returns_scalar", true);
            ci.source = e.str_at("source");
            if (const Value* p = e.find("params")) read_params(*p, ci.params);
            if (const Value* g = e.find("output_globals")) read_params(*g, ci.output_globals);
            out.cuts.push_back(std::move(ci));
        }
    if (const Value* ss = doc.find("stub_sigs"); ss && ss->is_array())
        for (const auto& e : ss->elems()) {
            StubSig s;
            s.name = e.str_at("name"); s.return_type_text = e.str_at("return_type");
            s.returns_void = e.bool_at("returns_void"); s.returns_scalar = e.bool_at("returns_scalar", true);
            if (const Value* p = e.find("params")) read_params(*p, s.params);
            out.stub_sigs.push_back(std::move(s));
        }
    if (const Value* eg = doc.find("extern_globals")) read_params(*eg, out.extern_globals);
    out.coverage_enabled = doc.bool_at("coverage_enabled");
    out.rich_stubs_enabled = doc.bool_at("rich_stubs_enabled");   // M5 (additive; absent => false)
    out.data_driven_config = doc.bool_at("data_driven_config");   // M6 (additive; absent => false)
    if (const Value* rq = doc.find("requirements")) read_requirements(*rq, out.requirements);
    if (const Value* cp = doc.find("coverage_plan")) read_coverage_plan(*cp, out.coverage_plan);
    if (const Value* cs = doc.find("cases"); cs && cs->is_array())
        for (const auto& e : cs->elems()) { TestCase c; read_case(e, c); out.cases.push_back(std::move(c)); }
    if (const Value* env = doc.find("environment"))
        (void)environment::deserialize(env->as_str(), out.environment);  // best-effort; empty on fail
    return true;
}

}  // namespace cdi::testmodel
