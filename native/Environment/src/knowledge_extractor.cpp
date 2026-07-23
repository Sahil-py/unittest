#include "environment/knowledge_extractor.h"

#include <algorithm>
#include <cctype>
#include <set>
#include <unordered_map>

namespace cdi::environment {
namespace {

// Split a type string into (base identifier, pointer depth), dropping qualifiers and 'struct'.
// "struct QueueDefinition *" -> ("QueueDefinition", 1); "const TickType_t" -> ("TickType_t", 0).
std::pair<std::string, int> parse_type(std::string_view s) {
    std::string base; int depth = 0; std::string tok;
    auto flush = [&] {
        if (tok.empty()) return;
        if (tok != "const" && tok != "volatile" && tok != "struct" && tok != "union" && tok != "enum")
            base = tok;
        tok.clear();
    };
    for (char c : s) {
        if (c == '*') { ++depth; flush(); }
        else if (c == ' ' || c == '\t' || c == '(' || c == ')') flush();
        else tok += c;
    }
    flush();
    return {base, depth};
}

bool icontains(const std::string& s, const char* sub) {
    std::string a = s, b = sub;
    auto lower = [](unsigned char c){ return static_cast<char>(std::tolower(c)); };
    std::transform(a.begin(), a.end(), a.begin(), lower);
    std::transform(b.begin(), b.end(), b.begin(), lower);
    return a.find(b) != std::string::npos;
}

}  // namespace

KnowledgeExtractor::TagRef KnowledgeExtractor::resolve_tag(
    std::string_view type, const std::vector<ExtractorTypedef>& typedefs) {
    std::unordered_map<std::string, std::string> map;
    for (const auto& td : typedefs) map[td.alias] = td.underlying;

    auto [base, depth] = parse_type(type);
    std::set<std::string> seen;
    while (map.count(base) && !seen.count(base)) {
        seen.insert(base);
        auto [b2, d2] = parse_type(map[base]);
        depth += d2;
        base = b2;
    }
    return {base, depth};
}

ConstructorIndex KnowledgeExtractor::extract(const SignatureInventory& inv,
                                             const KnowledgeHints& hints) {
    // Struct tags = anything a typedef underlies with a 'struct/union/enum TAG'.
    std::set<std::string> struct_tags;
    for (const auto& td : inv.typedefs) {
        std::string u = td.underlying;
        if (u.find("struct ") != std::string::npos || u.find("union ") != std::string::npos ||
            u.find("enum ") != std::string::npos) {
            auto [tag, d] = parse_type(u);
            if (!tag.empty()) struct_tags.insert(tag);
        }
    }
    auto is_object = [&](const std::string& tag) { return !tag.empty() && struct_tags.count(tag) != 0; };

    // Build the typedef map ONCE (not per resolve call) - the model of a preprocessed TU has
    // thousands of typedefs/functions, so a per-call rebuild is quadratic and hangs.
    std::unordered_map<std::string, std::string> tdmap;
    tdmap.reserve(inv.typedefs.size());
    for (const auto& td : inv.typedefs) tdmap.emplace(td.alias, td.underlying);
    auto resolve = [&](std::string_view type) -> TagRef {
        auto [base, depth] = parse_type(type);
        std::set<std::string> seen;
        for (auto it = tdmap.find(base); it != tdmap.end() && seen.insert(base).second; it = tdmap.find(base)) {
            auto [b2, d2] = parse_type(it->second);
            depth += d2; base = b2;
        }
        return {base, depth};
    };
    // Group typedef aliases by the tag they resolve to (once).
    std::unordered_map<std::string, std::vector<std::string>> aliases_by_tag;
    for (const auto& td : inv.typedefs) {
        std::string t = resolve(td.alias).tag;
        if (is_object(t)) aliases_by_tag[t].push_back(td.alias);
    }

    // Per-tag accumulators.
    struct Acc {
        std::vector<const ExtractorFunction*> ctors;      // return an object pointer
        std::vector<const ExtractorFunction*> outparam;   // scalar return + T** out-param
        std::vector<std::string> inits, destroys, resets, ops, configs;
    };
    std::unordered_map<std::string, Acc> byTag;

    auto is_static_type = [](const std::string& base){ return base.rfind("Static", 0) == 0; };

    for (const auto& f : inv.functions) {
        TagRef ret = resolve(f.return_type);

        // constructor by return type (structural).
        if (is_object(ret.tag) && ret.pointer_depth >= 1)
            byTag[ret.tag].ctors.push_back(&f);

        bool ret_scalar = !is_object(ret.tag);
        for (const auto& pt : f.param_types) {
            TagRef pr = resolve(pt);
            if (!is_object(pr.tag)) continue;
            if (ret_scalar && pr.pointer_depth >= 2) {          // T** out-param + scalar return
                byTag[pr.tag].outparam.push_back(&f);
            } else if (pr.pointer_depth == 1) {                 // takes the object handle/struct*
                if (icontains(f.name, "Delete") || icontains(f.name, "Destroy") || icontains(f.name, "Free"))
                    byTag[pr.tag].destroys.push_back(f.name);
                else if (icontains(f.name, "Initialise") || icontains(f.name, "Initialize") || icontains(f.name, "Init"))
                    byTag[pr.tag].inits.push_back(f.name);
                else if (icontains(f.name, "Reset"))
                    byTag[pr.tag].resets.push_back(f.name);
                else
                    byTag[pr.tag].ops.push_back(f.name);
            }
        }
    }

    // hint lookups
    auto hint_family = [&](const std::string& tag, const std::vector<std::string>& aliases) {
        for (const auto& [key, fam] : hints.families)
            if (key == tag || std::find(aliases.begin(), aliases.end(), key) != aliases.end()) return fam;
        return ObjectFamily::Unknown;
    };
    auto hint_pref = [&](const std::string& tag) -> std::string {
        for (const auto& [t, c] : hints.preferred_ctor) if (t == tag) return c;
        return {};
    };

    ConstructorIndex index;
    for (auto& [tag, acc] : byTag) {
        // all typedef aliases that resolve to this tag (precomputed once, above).
        const std::vector<std::string>& aliases = aliases_by_tag[tag];

        // primary constructor: prefer dynamic (no Static param), then fewest params, deterministic.
        auto choose = [&](std::vector<const ExtractorFunction*> pool) -> std::string {
            if (pool.empty()) return {};
            std::string pref = hint_pref(tag);
            if (!pref.empty())
                for (auto* f : pool) if (f->name == pref) return pref;
            std::vector<const ExtractorFunction*> dynamic;
            for (auto* f : pool) {
                bool st = false;
                for (const auto& pt : f->param_types)
                    if (is_static_type(parse_type(pt).first)) { st = true; break; }
                if (!st) dynamic.push_back(f);
            }
            auto& use = dynamic.empty() ? pool : dynamic;
            std::sort(use.begin(), use.end(), [](const ExtractorFunction* a, const ExtractorFunction* b){
                if (a->param_types.size() != b->param_types.size()) return a->param_types.size() < b->param_types.size();
                if (a->name.size() != b->name.size()) return a->name.size() < b->name.size();
                return a->name < b->name;
            });
            return use.front()->name;
        };

        ConstructorInfo ci;
        ci.object_type = tag;                          // set per-alias below
        ci.constructor = acc.ctors.empty() ? choose(acc.outparam) : choose(acc.ctors);
        ci.destructor  = acc.destroys.empty() ? std::string{} : *std::min_element(acc.destroys.begin(), acc.destroys.end());
        ci.initializer = acc.inits.empty()    ? std::string{} : *std::min_element(acc.inits.begin(), acc.inits.end());
        ci.reset       = acc.resets.empty()   ? std::string{} : *std::min_element(acc.resets.begin(), acc.resets.end());
        ci.operations  = acc.ops;
        ci.family      = hint_family(tag, aliases);

        // Only a BUILDABLE object is registered: it must have a constructor (returned/out-param) or
        // an in-place initializer. A type seen only as an operation parameter stays Unknown - we
        // recognise the type but do not know how to construct it, and must never guess.
        if (ci.constructor.empty() && ci.initializer.empty()) continue;

        // register under the tag name and every alias, so any spelling resolves.
        std::vector<std::string> keys = aliases; keys.push_back(tag);
        for (const auto& k : keys) { ConstructorInfo e = ci; e.object_type = k; index.register_type(std::move(e)); }
    }
    return index;
}

}  // namespace cdi::environment
