#include "product/test_environment_store.h"

#include "core/json.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace cdi::product {
namespace {

using core::Status;
using core::json::Type;
using core::json::Value;

// Schema framing (P0 Design Spec 2.1). File-local: not part of the public surface.
constexpr const char* kObjectKind          = "cdi.test_environment";
constexpr long long   kCurrentSchemaVersion = 1;

Value strings_array(const std::vector<std::string>& xs) {
    Value a = Value::make_array();
    for (const auto& s : xs) a.push(Value::of(s));
    return a;
}

void read_strings(const Value* a, std::vector<std::string>& out) {
    if (!a || !a->is_array()) return;
    for (const auto& e : a->elems()) out.push_back(e.as_str());
}

// Schema-version dispatch hook. v1 is the only version, so this is a no-op today; it is the single
// place a future NON-additive migration step would rewrite fields. (No migration logic beyond this.)
void migrate(Value& /*doc*/, long long /*from_version*/) { /* v1: nothing to migrate */ }

// The keys the environment schema owns. A top-level key not in this set is an "unknown" key and is
// preserved verbatim (P1 Stage 0) rather than consumed.
bool is_known_key(const std::string& k) {
    return k == "object_kind" || k == "schema_version" || k == "id" || k == "name"
        || k == "description" || k == "search_list" || k == "units" || k == "stub_decisions"
        || k == "compiler" || k == "coverage";
}

// Build the known-key document in fixed order. Shared by both serialize forms so the P0 output is
// produced by exactly one code path (no duplication, no drift).
Value build_doc(const TestEnvironment& env) {
    Value doc = Value::make_object();
    doc.set("object_kind", Value::of(kObjectKind));
    doc.set("schema_version", Value::of(kCurrentSchemaVersion));
    doc.set("id", Value::of(env.id));
    doc.set("name", Value::of(env.name));
    doc.set("description", Value::of(env.description));

    Value sl = Value::make_object();
    sl.set("source_dirs", strings_array(env.search_list.source_dirs));
    sl.set("include_dirs", strings_array(env.search_list.include_dirs));
    sl.set("defines", strings_array(env.search_list.defines));
    doc.set("search_list", std::move(sl));

    Value us = Value::make_array();
    for (const auto& u : env.units) {
        Value o = Value::make_object();
        o.set("path", Value::of(u.path));
        o.set("role", Value::of(u.role));
        us.push(std::move(o));
    }
    doc.set("units", std::move(us));

    // Stub decisions (P1 Stage 2), always emitted (possibly []) in model order - same convention as
    // units/search_list, so output stays deterministic.
    Value ds = Value::make_array();
    for (const auto& d : env.stub_decisions) {
        Value o = Value::make_object();
        o.set("unit_path", Value::of(d.unit_path));
        o.set("function", Value::of(d.function));
        o.set("state", Value::of(d.state));
        ds.push(std::move(o));
    }
    doc.set("stub_decisions", std::move(ds));

    // Compiler configuration (P2 Stage A), always emitted in fixed order. Portable intent only - no
    // toolchain path. (Empty default serializes as an empty profile / zeroed target.)
    Value cc = Value::make_object();
    cc.set("profile", Value::of(env.compiler.profile));
    cc.set("flags", strings_array(env.compiler.flags));
    Value tm = Value::make_object();
    tm.set("int_bits", Value::of(env.compiler.target.int_bits));
    tm.set("long_bits", Value::of(env.compiler.target.long_bits));
    tm.set("long_long_bits", Value::of(env.compiler.target.long_long_bits));
    tm.set("pointer_bits", Value::of(env.compiler.target.pointer_bits));
    tm.set("dialect", strings_array(env.compiler.target.dialect));
    cc.set("target", std::move(tm));
    doc.set("compiler", std::move(cc));

    // Coverage configuration (P2 Stage B), always emitted in fixed order. Portable intent only - no
    // coverage data or reports. (Empty default serializes as kind "None" / no exclusions.)
    Value cov = Value::make_object();
    cov.set("kind", Value::of(env.coverage.kind));
    cov.set("exclusions", strings_array(env.coverage.exclusions));
    doc.set("coverage", std::move(cov));

    return doc;
}

}  // namespace

std::string serialize(const TestEnvironment& env) {
    // Fixed insertion order -> deterministic output (Core json preserves member order).
    return build_doc(env).dump();
}

std::string serialize(const TestEnvironment& env, const core::json::Value& extras) {
    Value doc = build_doc(env);
    if (extras.is_object()) {
        // Append unknown keys AFTER the known ones, in sorted key order -> deterministic output.
        // (Empty/Null extras => nothing appended => byte-identical to the P0 form.)
        std::vector<const std::pair<std::string, Value>*> ms;
        for (const auto& m : extras.members())
            if (!is_known_key(m.first)) ms.push_back(&m);
        std::sort(ms.begin(), ms.end(),
                  [](const auto* a, const auto* b) { return a->first < b->first; });
        for (const auto* m : ms) doc.set(m->first, m->second);   // copies the (possibly nested) value
    }
    return doc.dump();
}

core::Result<TestEnvironment> deserialize(std::string_view text) {
    Value ignore;
    return deserialize(text, ignore);
}

core::Result<TestEnvironment> deserialize(std::string_view text, core::json::Value& out_extras) {
    std::string parse_error;
    Value doc = core::json::parse(text, parse_error);
    if (!parse_error.empty() || !doc.is_object()) return Status::MalformedInput;

    // --- Required framing ---
    const Value* kind = doc.find("object_kind");
    if (!kind || kind->as_str() != kObjectKind) return Status::MalformedInput;

    const Value* sv = doc.find("schema_version");
    if (!sv || sv->type() != Type::Number) return Status::MalformedInput;
    const long long version = sv->as_int();
    if (version > kCurrentSchemaVersion) return Status::Unsupported;   // newer: refuse, never mis-read
    migrate(doc, version);                                             // dispatch hook (no-op for v1)

    // --- Required model fields: the KEY must be present (an empty value is valid and round-trips) ---
    const Value* id   = doc.find("id");
    const Value* name = doc.find("name");
    if (!id   || id->type()   != Type::String) return Status::MalformedInput;
    if (!name || name->type() != Type::String) return Status::MalformedInput;

    TestEnvironment env;
    env.id          = id->as_str();
    env.name        = name->as_str();
    env.description  = doc.str_at("description");   // optional -> default ""

    // --- Optional SearchList ---
    if (const Value* sl = doc.find("search_list"); sl && sl->is_object()) {
        read_strings(sl->find("source_dirs"),  env.search_list.source_dirs);
        read_strings(sl->find("include_dirs"), env.search_list.include_dirs);
        read_strings(sl->find("defines"),      env.search_list.defines);
    }

    // --- Optional units (each requires a path; role is reserved, defaults to "UUT") ---
    if (const Value* us = doc.find("units"); us && us->is_array()) {
        for (const auto& e : us->elems()) {
            if (!e.is_object()) return Status::MalformedInput;
            const Value* p = e.find("path");
            if (!p || p->type() != Type::String) return Status::MalformedInput;   // path required
            Unit u;
            u.path = p->as_str();
            u.role = e.str_at("role", "UUT");
            env.units.push_back(std::move(u));
        }
    }

    // --- Optional stub decisions (P1 Stage 2). Absent => empty (older files load unchanged). ---
    // Lenient read: each element must be an object (like a unit), but empty/absent members load as ""
    // and are left to Tier-1 validation rather than failing the whole load.
    if (const Value* ds = doc.find("stub_decisions"); ds && ds->is_array()) {
        for (const auto& e : ds->elems()) {
            if (!e.is_object()) return Status::MalformedInput;
            StubDecision d;
            d.unit_path = e.str_at("unit_path");
            d.function  = e.str_at("function");
            d.state     = e.str_at("state");
            env.stub_decisions.push_back(std::move(d));
        }
    }

    // --- Optional compiler configuration (P2 Stage A). Absent => empty (older files load unchanged). ---
    if (const Value* cc = doc.find("compiler"); cc && cc->is_object()) {
        env.compiler.profile = cc->str_at("profile");
        read_strings(cc->find("flags"), env.compiler.flags);
        if (const Value* tm = cc->find("target"); tm && tm->is_object()) {
            env.compiler.target.int_bits       = static_cast<int>(tm->int_at("int_bits"));
            env.compiler.target.long_bits      = static_cast<int>(tm->int_at("long_bits"));
            env.compiler.target.long_long_bits = static_cast<int>(tm->int_at("long_long_bits"));
            env.compiler.target.pointer_bits   = static_cast<int>(tm->int_at("pointer_bits"));
            read_strings(tm->find("dialect"), env.compiler.target.dialect);
        }
    }

    // --- Optional coverage configuration (P2 Stage B). Absent => default kind "None". ---
    if (const Value* cov = doc.find("coverage"); cov && cov->is_object()) {
        env.coverage.kind = cov->str_at("kind", "None");
        read_strings(cov->find("exclusions"), env.coverage.exclusions);
    }

    // Capture every top-level key the schema does not know, verbatim, for round-trip preservation.
    // Set only on success (all-or-nothing); nested unknowns inside known objects are out of scope here.
    out_extras = Value::make_object();
    for (const auto& m : doc.members())
        if (!is_known_key(m.first)) out_extras.set(m.first, m.second);

    return env;
}

}  // namespace cdi::product
