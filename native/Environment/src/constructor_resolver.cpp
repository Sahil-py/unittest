#include "environment/constructor_resolver.h"

#include <algorithm>
#include <array>

namespace cdi::environment {

const char* to_string(ResolutionStatus s) noexcept {
    switch (s) {
        case ResolutionStatus::Resolved:           return "resolved";
        case ResolutionStatus::MultipleCandidates: return "multiple";
        case ResolutionStatus::Unknown:            return "unknown";
        case ResolutionStatus::Unsupported:        return "unsupported";
    }
    return "unknown";
}

namespace {

bool ends_with(std::string_view s, std::string_view suf) {
    return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
}

}  // namespace

// Strip qualifiers and pointer stars, collapse whitespace, and return the core type identifier.
// Reports whether the declared type was a pointer.
std::string ConstructorResolver::normalize_type(std::string_view declared, bool* is_pointer) {
    bool ptr = false;
    std::string out;
    // tokenize on spaces/stars, dropping qualifiers.
    std::string tok;
    auto flush = [&](void) {
        if (tok.empty()) return;
        if (tok != "const" && tok != "volatile" && tok != "struct" && tok != "*") {
            if (!out.empty()) out += ' ';
            out += tok;
        }
        tok.clear();
    };
    for (char c : declared) {
        if (c == '*') { ptr = true; flush(); }
        else if (c == ' ' || c == '\t') flush();
        else tok += c;
    }
    flush();
    if (is_pointer) *is_pointer = ptr;
    return out;
}

bool ConstructorResolver::is_scalar_type(std::string_view base) noexcept {
    static const std::array<std::string_view, 22> kScalars = {
        "void", "char", "short", "int", "long", "float", "double", "signed", "unsigned",
        "size_t", "TickType_t", "BaseType_t", "UBaseType_t", "EventBits_t", "StackType_t",
        "configSTACK_DEPTH_TYPE", "uint8_t", "uint16_t", "uint32_t", "uint64_t", "_Bool", "bool"
    };
    for (auto s : kScalars) if (base == s) return true;
    return false;
}

ResolvedObject ConstructorResolver::resolve_one(const char* binding_kind, const Binding& b) const {
    ResolvedObject r;
    r.binding = binding_kind;
    r.symbol_name = b.first;
    r.declared_type = b.second;
    bool is_ptr = false;
    r.base_type = normalize_type(b.second, &is_ptr);

    // Known object type -> resolved from the index.
    if (const ConstructorInfo* info = index_.by_object_type(r.base_type)) {
        r.family = info->family;
        r.constructor = info->constructor;
        r.initializer = info->initializer;
        r.destructor  = info->destructor;
        r.lifecycle   = index_.lifecycle(r.base_type);
        r.status = ResolutionStatus::Resolved;
        r.note = info->has_constructor() ? "constructor known" : "initialised in place";
        return r;
    }

    // Object-like but not in the index: a handle or a pointer to a typedef'd struct we do not know.
    const bool object_like = ends_with(r.base_type, "Handle_t") ||
                             r.base_type == "List_t" || r.base_type == "ListItem_t" ||
                             (is_ptr && ends_with(r.base_type, "_t") && !is_scalar_type(r.base_type));
    if (object_like) {
        r.status = ResolutionStatus::Unknown;
        r.note = "object requires construction; no constructor known for this type";
        return r;
    }

    // A data buffer or a callback: examined, but not a constructor-buildable object.
    r.status = ResolutionStatus::Unsupported;
    if (r.declared_type.find("(*") != std::string::npos || ends_with(r.base_type, "Function_t"))
        r.note = "callback/function pointer - needs a stub, not a constructor";
    else
        r.note = "data buffer/pointer - needs storage, not a constructor";
    return r;
}

CutResolution ConstructorResolver::resolve(std::string_view cut_name,
                                           const std::vector<Binding>& params,
                                           const std::vector<Binding>& read_globals) const {
    CutResolution res;
    res.cut_name = std::string(cut_name);

    auto consider = [&](const char* kind, const Binding& b) {
        bool is_ptr = false;
        std::string base = normalize_type(b.second, &is_ptr);
        // Pure scalars require no construction - not objects.
        if (!is_ptr && is_scalar_type(base)) return;
        // A plain scalar-pointer with no object shape is a data buffer (handled as Unsupported), but
        // a bare scalar by value is skipped above. Everything else is examined.
        ResolvedObject r = resolve_one(kind, b);
        switch (r.status) {
            case ResolutionStatus::Resolved:           res.resolved++;    break;
            case ResolutionStatus::MultipleCandidates: res.ambiguous++;   break;
            case ResolutionStatus::Unknown:            res.unknown++;     break;
            case ResolutionStatus::Unsupported:        res.unsupported++; break;
        }
        res.objects.push_back(std::move(r));
    };

    for (const auto& p : params)       consider("parameter", p);
    for (const auto& g : read_globals) consider("global", g);
    return res;
}

void ConstructorResolver::populate(const CutResolution& res, EnvironmentModel& out) const {
    int order = 0;
    // setup: construct each resolved object (in encounter order)
    for (const auto& o : res.objects) {
        if (o.status != ResolutionStatus::Resolved) continue;   // never guess
        std::string id = "obj-" + o.symbol_name;
        ObjectInstance inst;
        inst.id = id;
        inst.type_name = o.base_type;
        inst.instance_name = "cdi_env_" + o.symbol_name;
        out.add_object(std::move(inst));

        const std::string& ctor = o.constructor.empty() ? o.initializer : o.constructor;
        if (!ctor.empty()) {
            SetupAction s;
            s.order = ++order; s.kind = "call"; s.target_id = id; s.expression = ctor;
            out.setup_actions.push_back(std::move(s));
        }
    }
    // teardown: destroy in reverse order
    for (auto it = res.objects.rbegin(); it != res.objects.rend(); ++it) {
        if (it->status != ResolutionStatus::Resolved || it->destructor.empty()) continue;
        TeardownAction t;
        t.order = ++order; t.kind = "call"; t.target_id = "obj-" + it->symbol_name;
        t.expression = it->destructor;
        out.teardown_actions.push_back(std::move(t));
    }
}

}  // namespace cdi::environment
