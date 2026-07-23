#include "testmodel/builder.h"
#include "testmodel/identity.h"

#include "environment/constructor_resolver.h"
#include "environment/fixture_builder.h"
#include "environment/freertos_knowledge.h"
#include "environment/knowledge_extractor.h"
#include "generation/c_printer.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace cdi::testmodel {

using cdi::frontend::Type;
using cdi::frontend::TypeKind;
using cdi::frontend::TagKind;
using cdi::frontend::Decl;
using cdi::frontend::DeclKind;
using cdi::semantic::Symbol;
using cdi::strategy::TestRequirement;
using cdi::strategy::OracleClass;
using generation::format_type;

namespace {

// A value that leaves its target at the default the harness would use anyway - 0 for a scalar/enum,
// a valid (non-NULL) object for a pointer - contributes nothing: the case runs the SAME state as one
// that never mentioned the target. So "st->accumulator = 0", "arg = 0", "st = valid" and the bare
// nominal test are one input, not four. Only genuine departures - NULL, a boundary, a nominal-but-
// nonzero value - are part of the state's identity. Empty result == the all-default (nominal) state.
bool is_default_value(const std::string& value) {
    return value == "0" || value == "valid";
}

std::string canonical_state_sig(const TestCase& c) {
    std::vector<std::string> parts;
    for (const InputValue& in : c.inputs) {
        if (is_default_value(in.value)) continue;   // no-op override
        parts.push_back(in.target + "=" + in.value);
    }
    std::sort(parts.begin(), parts.end());
    std::string sig;
    for (const std::string& p : parts) { sig += p; sig += '\x1f'; }
    return sig;
}

bool is_void(const Type* t) {
    return t && t->kind == TypeKind::Builtin && (t->builtin & cdi::frontend::BT_void);
}
// Follow a typedef chain to what it ultimately aliases: `bcn_status` -> the enum, `bcn_i32` ->
// `int32_t` -> `int`. `Type::resolved` is the typedef Decl (filled by semantics); its `type` is the
// alias. Bounded against a malformed self-referential typedef. Returns the input unchanged when it
// is not a typedef or cannot be resolved (e.g. a missing header).
const Type* strip_typedefs(const Type* t) {
    for (int guard = 0; guard < 32 && t != nullptr && t->kind == TypeKind::Typedef; ++guard) {
        if (t->resolved == nullptr || t->resolved->kind != DeclKind::Typedef ||
            t->resolved->type == nullptr) {
            break;
        }
        t = t->resolved->type;
    }
    return t;
}

// A scalar the harness can DRIVE and CAPTURE (castable to/from long long): builtin non-void,
// pointer, or enum. Typedefs are resolved first - real code returns `uint32_t` or a status enum,
// never a bare `int`, and treating the typedef as an opaque aggregate silently disabled the
// automatic return-value oracle for nearly every function (found on the Beacon corpus).
bool is_scalar(const Type* t) {
    if (!t) return false;
    t = strip_typedefs(t);
    if (!t) return false;
    if (t->kind == TypeKind::Tag && t->tag == TagKind::Enum) return true;   // enum ~ int
    if (t->kind == TypeKind::Pointer) return true;
    if (t->kind == TypeKind::Builtin) return (t->builtin & cdi::frontend::BT_void) == 0;
    return false;
}
OracleSpec::Class map_oracle(OracleClass c) {
    switch (c) {
        case OracleClass::AutomaticallyVerifiable: return OracleSpec::Class::Automatic;
        case OracleClass::StubDriven:              return OracleSpec::Class::StubDriven;
        case OracleClass::UserAssertionRequired:   return OracleSpec::Class::UserRequired;
        default:                                   return OracleSpec::Class::Unknown;
    }
}

}  // namespace

void TestProjectBuilder::ensure_fixture_index() {
    if (fixture_index_built_) return;
    fixture_index_built_ = true;
    environment::SignatureInventory inv;
    if (auto* fs = sema_.file_scope())
        for (const auto& [name, sym] : fs->ordinary)
            if (sym && sym->kind == cdi::semantic::SymbolKind::Typedef && sym->type)
                inv.typedefs.push_back({name, format_type(sym->type)});
    for (const auto& fi : prog_.functions) {
        if (!fi.sym || !fi.sym->type || fi.sym->type->kind != TypeKind::Function) continue;
        environment::ExtractorFunction f;
        f.name        = std::string(fi.sym->name);
        f.return_type = fi.sym->type->inner ? format_type(fi.sym->type->inner) : "void";
        for (const Decl* p : fi.sym->type->params)
            if (p && p->type) f.param_types.push_back(format_type(p->type));
        inv.functions.push_back(std::move(f));
    }
    fixture_index_ = environment::KnowledgeExtractor::extract(inv, environment::freertos_hints());
}

TestProject TestProjectBuilder::build(const analysis::FunctionInfo& cut,
                                      const strategy::TestPlan& plan, std::string_view cut_source) {
    TestProject proj;
    proj.name = "tests_" + plan.function;
    proj.profile_id = profile_ ? std::string(profile_->id()) : "unknown";
    proj.source_unit = "cut.c";

    // --- CUT signature (render context) ---
    const Type* ft = cut.sym ? cut.sym->type : nullptr;
    CutInfo ci;
    ci.name = plan.function;
    ci.source = std::string(cut_source);
    const Type* ret = (ft && ft->kind == TypeKind::Function) ? ft->inner : nullptr;
    ci.return_type_text = ret ? format_type(ret) : "void";
    ci.returns_void = is_void(ret) || !ret;
    ci.returns_scalar = is_scalar(ret);
    std::vector<std::pair<std::string, const Type*>> params;   // name -> type (in order)
    if (ft && ft->kind == TypeKind::Function)
        for (const Decl* p : ft->params) {
            if (!p->type || is_void(p->type)) continue;
            const std::size_t idx = params.size();   // the renderer names this local cdi_p{idx}
            std::string nm = p->name.empty() ? ("p" + std::to_string(idx)) : std::string(p->name);
            // type_text: abstract declarator (for casts). decl: the complete local declaration,
            // with the name INSIDE the type, so function-pointer/array locals are valid C. Both go
            // through the one declarator printer - never type+name concatenation (see renderer).
            ParamSig ps;
            ps.name      = nm;
            ps.type_text = generation::format_decl(p->type, "");
            ps.decl      = generation::format_decl(p->type, "cdi_p" + std::to_string(idx));
            // WI-08 SPIKE: for a pointer-to-struct, record the struct type so the renderer can
            // materialise an object when a case drives one of its members. Typedefs are stripped so
            // `cmd_state *` (itself a typedef chain) still yields a spellable object type.
            if (const Type* pt = strip_typedefs(p->type);
                pt != nullptr && pt->kind == TypeKind::Pointer && pt->inner != nullptr) {
                const Type* pointee = strip_typedefs(pt->inner);
                if (pointee != nullptr && pointee->kind == TypeKind::Tag &&
                    pointee->tag != TagKind::Enum) {
                    // Spell the ORIGINAL (typedef) name where there is one - it is what the source
                    // uses and what compiles cleanly; fall back to the stripped tag type.
                    ps.pointee_type_text = format_type(pt->inner);
                }
            }
            ci.params.push_back(std::move(ps));
            params.emplace_back(nm, p->type);
        }
    // Globals the CUT writes are observable outputs the oracle can record/verify (scalars only).
    for (const Symbol* g : cut.writes_globals)
        if (g && g->type && is_scalar(g->type))
            ci.output_globals.push_back(ParamSig{std::string(g->name), format_type(g->type)});

    // FB1: generate a runtime fixture (gated by CDI_FIXTURES). Off -> ci.fixture stays empty ->
    // rendering unchanged. On -> derive constructors from the whole program (EK1 extractor), resolve
    // this CUT's object parameters, and build the construct-before / destroy-after fixture. No
    // inference beyond the already-produced EnvironmentModel.
    if (std::getenv("CDI_FIXTURES")) {
        ensure_fixture_index();
        environment::ConstructorResolver resolver(fixture_index_);
        std::vector<environment::ConstructorResolver::Binding> binds;
        for (const auto& pr : params) binds.push_back({pr.first, format_type(pr.second)});
        environment::CutResolution res = resolver.resolve(ci.name, binds);
        environment::EnvironmentModel env;
        resolver.populate(res, env);
        ci.fixture = environment::FixtureBuilder::build(env);
    }
    proj.cuts.push_back(ci);

    // --- Stub signatures ---
    for (const auto& ext : prog_.externals) {
        if (ext.kind != analysis::External::Kind::Function) continue;
        // FB1: the fixture provides a real implementation for some functions (e.g. pvPortMalloc);
        // skip their stubs so there is no duplicate definition.
        if (!ci.fixture.provided.empty()) {
            bool provided = false;
            for (const auto& pn : ci.fixture.provided) if (ext.name == pn) { provided = true; break; }
            if (provided) continue;
        }
        // Standard-library functions (memcpy, malloc, ...) must be LINKED against the real
        // implementation, never stubbed. A stub both CONFLICTS with the real prototype already
        // present in the (compiler-preprocessed) translation unit - e.g. the .i's <string.h> -
        // and, if it did compile, would break real memory/string operations at run time.
        if (ext.origin == analysis::External::Origin::StdLib) continue;
        // Skip any external whose real function signature we could not determine. Emitting the
        // fallback `int(void)` stub is guaranteed wrong: for a function actually DEFINED in the
        // (compiler-preprocessed) TU - e.g. a GNU extern-inline compiler intrinsic such as
        // _mm256_undefined_pd, whose attribute-decorated declarator the frozen parser does not
        // fully model - the wrong stub conflicts with the real definition. Without a known
        // prototype we cannot emit a correct stub, so we emit none and let the real
        // declaration/definition already present in the TU stand.
        if (!(ext.sym && ext.sym->type && ext.sym->type->kind == TypeKind::Function)) {
            // ...but say so. The reasoning above holds only when the TU really does define the
            // symbol. When it does NOT - `vPortGenerateSimulatedInterrupt` is merely DECLARED in
            // portmacro.h and defined in a port .c that is not part of the harness - emitting
            // nothing leaves a call with no definition, and the harness fails to LINK.
            //
            // The engine cannot tell the two apart from a missing signature alone, so it must not
            // pretend it can. Generation reported success while producing 16 tests that could not
            // build; recording the name turns an opaque `cl.exe compilation failed` into a stated,
            // named limitation. Silence was the actual defect (WI-44).
            proj.unstubbable_externals.push_back(std::string(ext.name));
            continue;
        }
        const Type* et = ext.sym->type;
        StubSig s; s.name = std::string(ext.name);
        s.return_type_text = et->inner ? format_type(et->inner) : "int";
        s.returns_void = is_void(et->inner);
        s.returns_scalar = is_scalar(et->inner);
        for (const Decl* p : et->params)
            if (p->type && !is_void(p->type))
                s.params.push_back(ParamSig{"", format_type(p->type)});
        proj.stub_sigs.push_back(std::move(s));
    }

    // External globals (undefined here) need storage so the harness links.
    for (const auto& gi : prog_.globals) {
        if (gi.defined || !gi.sym || !gi.sym->type) continue;
        // Render the COMPLETE declarator (name inside the type) via the same declarator printer M7
        // uses. `type_text + " " + name` cannot express array or function-pointer globals - e.g.
        // `struct X arr[]` came out as `struct X [] arr` and did not compile (B4a).
        proj.extern_globals.push_back(
            ParamSig{std::string(gi.sym->name), generation::format_decl(gi.sym->type, gi.sym->name)});
    }

    auto default_stubs = [&]() {
        std::vector<StubConfig> v;
        for (const auto& e : plan.external_deps) v.push_back(StubConfig{std::string(e), false, 0, false, 0});
        return v;
    };
    auto make_case = [&](const TestRequirement& r, const std::string& value) {
        TestCase c;
        c.id = static_cast<int>(proj.cases.size()) + 1;
        c.cut = plan.function;
        c.category = std::string(strategy::to_string(r.category));
        c.oracle.classification = map_oracle(plan.oracle);
        c.oracle.reason = plan.oracle_reason;
        c.requirement_links.push_back(r.description);
        c.stubs = default_stubs();
        if (!r.target.empty() && !value.empty())
            c.inputs.push_back(InputValue{
                r.target_kind == strategy::TargetKind::Global ? InputValue::Kind::Global
                                                              : InputValue::Kind::Parameter,
                r.target, r.target_type_text, value});
        std::string vlabel = value; for (char& ch : vlabel) if (!std::isalnum((unsigned char)ch)) ch = '_';
        c.name = "test_" + std::to_string(c.id) + "_" + c.category + (vlabel.empty()?"":"_"+vlabel);
        for (char& ch : c.name) if (!(std::isalnum((unsigned char)ch) || ch=='_')) ch = '_';
        // WI-01: the content key is computed AFTER inputs and stubs are populated - it is a
        // function of them, so computing it earlier would key on an empty case.
        c.stable_key = compute_stable_key(c);
        proj.cases.push_back(std::move(c));
    };

    // A COMBINATION requirement drives several inputs TOGETHER in one case - the only way to cross a
    // boundary that lives on a compound expression (e.g. an overflow guard on `accumulator + arg`).
    auto make_combo_case = [&](const TestRequirement& r) {
        TestCase c;
        c.id = static_cast<int>(proj.cases.size()) + 1;
        c.cut = plan.function;
        c.category = std::string(strategy::to_string(r.category));
        c.oracle.classification = map_oracle(plan.oracle);
        c.oracle.reason = plan.oracle_reason;
        c.requirement_links.push_back(r.description);
        c.stubs = default_stubs();
        std::string label;
        for (const strategy::ComboAssignment& a : r.combo) {
            if (a.target.empty() || a.value.empty()) continue;
            c.inputs.push_back(InputValue{
                a.target_kind == strategy::TargetKind::Global ? InputValue::Kind::Global
                                                              : InputValue::Kind::Parameter,
                a.target, a.target_type_text, a.value});
            if (label.empty()) label = a.value;
        }
        for (char& ch : label) if (!std::isalnum((unsigned char)ch)) ch = '_';
        c.name = "test_" + std::to_string(c.id) + "_" + c.category + "_combo" +
                 (label.empty() ? "" : "_" + label);
        for (char& ch : c.name) if (!(std::isalnum((unsigned char)ch) || ch == '_')) ch = '_';
        c.stable_key = compute_stable_key(c);
        proj.cases.push_back(std::move(c));
    };

    std::vector<const TestRequirement*> nominal;
    for (const TestRequirement& r : plan.requirements) {
        if (!r.combo.empty()) { make_combo_case(r); continue; }
        // Drivability was decided ONCE, by the Strategy Engine (resolve_lvalue). Do not re-derive
        // it here. An independent second opinion is exactly what silently collapsed every
        // requirement into one "nominal" test, and the two opinions cannot be kept in agreement
        // by hand - a member path like "ctx.state" has no name this module could even look up.
        const bool drivable = !r.values.empty() && r.target_kind != strategy::TargetKind::None;
        if (drivable) for (const std::string& v : r.values) make_case(r, v);
        else nominal.push_back(&r);
    }
    if (!nominal.empty()) {
        TestCase c;
        c.id = static_cast<int>(proj.cases.size()) + 1;
        c.cut = plan.function;
        c.category = "nominal";
        c.name = "test_" + std::to_string(c.id) + "_nominal";
        c.oracle.classification = map_oracle(plan.oracle);
        c.oracle.reason = plan.oracle_reason;
        for (const auto* r : nominal) c.requirement_links.push_back(r->description);
        c.stubs = default_stubs();
        // WI-01: the content key is computed AFTER inputs and stubs are populated - it is a
        // function of them, so computing it earlier would key on an empty case.
        c.stable_key = compute_stable_key(c);
        proj.cases.push_back(std::move(c));
    }

    // Fix C: COLLAPSE cases that drive the SAME input state. Every case sets one target and defaults
    // the rest, so "member = 0", "arg = 0", "ptr = valid" and the nominal test are the same run -
    // the bloat that makes a 4-branch function sprout a dozen tests. Keep one case per distinct
    // state, UNION the requirements the collapsed ones traced (no "what was being tested" is lost),
    // and renumber so ids/names stay contiguous. stable_key is content-derived and already correct
    // on the survivor, so it is left untouched.
    {
        std::vector<TestCase> deduped;
        std::map<std::string, std::size_t> by_sig;
        for (TestCase& c : proj.cases) {
            const std::string sig = canonical_state_sig(c);
            auto it = by_sig.find(sig);
            if (it == by_sig.end()) {
                by_sig[sig] = deduped.size();
                deduped.push_back(std::move(c));
            } else {
                TestCase& kept = deduped[it->second];
                for (std::string& link : c.requirement_links)
                    if (std::find(kept.requirement_links.begin(), kept.requirement_links.end(),
                                  link) == kept.requirement_links.end())
                        kept.requirement_links.push_back(std::move(link));
            }
        }
        for (std::size_t i = 0; i < deduped.size(); ++i) {
            TestCase& c = deduped[i];
            c.id = static_cast<int>(i) + 1;
            if (canonical_state_sig(c).empty()) {
                c.category = "nominal";
                c.name = "test_" + std::to_string(c.id) + "_nominal";
            } else {
                std::string vlabel;
                int nondefault = 0;
                for (const InputValue& in : c.inputs)
                    if (!is_default_value(in.value)) { if (vlabel.empty()) vlabel = in.value; ++nondefault; }
                for (char& ch : vlabel) if (!std::isalnum((unsigned char)ch)) ch = '_';
                // Two or more non-default inputs means a combination case: mark it so it is not
                // confused with the single-input boundary that shares its first value.
                const char* combo = nondefault >= 2 ? "_combo" : "";
                c.name = "test_" + std::to_string(c.id) + "_" + c.category + combo +
                         (vlabel.empty() ? "" : "_" + vlabel);
            }
            for (char& ch : c.name) if (!(std::isalnum((unsigned char)ch) || ch == '_')) ch = '_';
        }
        proj.cases = std::move(deduped);
    }
    return proj;
}

}  // namespace cdi::testmodel
