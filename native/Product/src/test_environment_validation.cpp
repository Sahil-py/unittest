#include "product/test_environment_validation.h"

#include "product/unit_role.h"
#include "product/stub_decision.h"

#include <cctype>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>

namespace cdi::product {
namespace {

using core::Category;
using core::DiagCode;
using core::Severity;

// Diagnostic codes for the Configuration category. String constants following the existing
// CDI-<CATEGORY>-<NNNN> scheme (e.g. CDI-PARSE-0001) - NOT a new diagnostic type.
constexpr DiagCode kMissingName     {"CDI-CONFIG-0001"};
constexpr DiagCode kMissingId       {"CDI-CONFIG-0002"};
constexpr DiagCode kEmptyUnits      {"CDI-CONFIG-0003"};
constexpr DiagCode kEmptyUnitPath   {"CDI-CONFIG-0004"};
constexpr DiagCode kDuplicateUnit   {"CDI-CONFIG-0005"};
constexpr DiagCode kMalformedDefine {"CDI-CONFIG-0006"};
constexpr DiagCode kInvalidRole     {"CDI-CONFIG-0007"};
constexpr DiagCode kDecisionUnitMissing {"CDI-CONFIG-0008"};   // decision -> unit not in environment
constexpr DiagCode kDecisionDontStub    {"CDI-CONFIG-0009"};   // decision on a DontStub unit
constexpr DiagCode kDecisionDuplicate   {"CDI-CONFIG-0010"};   // duplicate (unit_path, function)
constexpr DiagCode kDecisionBadState    {"CDI-CONFIG-0011"};   // state not in {real, stubbed}
constexpr DiagCode kDecisionMalformed   {"CDI-CONFIG-0012"};   // empty unit_path or function
// P2 Stage A - compiler configuration (Tier-1 structural).
constexpr DiagCode kCompilerMissing     {"CDI-CONFIG-0013"};   // no compiler configured (advisory)
constexpr DiagCode kCompilerMalformed   {"CDI-CONFIG-0014"};   // malformed compiler configuration
// P2 Stage B - coverage configuration (Tier-1 structural).
constexpr DiagCode kCoverageBadKind     {"CDI-CONFIG-0015"};   // unknown coverage kind
constexpr DiagCode kCoverageBadExclusion{"CDI-CONFIG-0016"};   // empty exclusion pattern
// Tier-2 (fact-aware) codes.
constexpr DiagCode kDecisionDangling    {"CDI-CONFIG-0020"};   // decision -> function analysis doesn't find
constexpr DiagCode kUutNoFunctions      {"CDI-CONFIG-0021"};   // UUT unit defines no functions per analysis
constexpr DiagCode kUnresolvedRef       {"CDI-CONFIG-0022"};   // referenced fn defined by no unit

// Pure-string path normalization for duplicate detection. Case-fold on Windows (paths are
// case-insensitive) and unify separators. FILESYSTEM-FREE: no <filesystem>, no I/O.
std::string normalize_path(std::string p) {
    for (char& c : p) {
        if (c == '\\') c = '/';
#ifdef _WIN32
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
#endif
    }
    return p;
}

bool valid_macro_name(std::string_view s) {
    if (s.empty()) return false;
    if (!(std::isalpha(static_cast<unsigned char>(s[0])) || s[0] == '_')) return false;
    for (char c : s)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_')) return false;
    return true;
}

// A define is "NAME" or "NAME=VALUE"; only the NAME must be a valid macro identifier.
bool valid_define(const std::string& d) {
    const std::string::size_type eq = d.find('=');
    const std::string_view name = (eq == std::string::npos)
        ? std::string_view(d)
        : std::string_view(d).substr(0, eq);
    return valid_macro_name(name);
}

}  // namespace

void validate(const TestEnvironment& env, core::DiagnosticSink& sink) {
    // Required identity (V9).
    if (env.name.empty())
        sink.raise(Severity::Error, Category::Configuration, kMissingName, "environment has no name");
    if (env.id.empty())
        sink.raise(Severity::Error, Category::Configuration, kMissingId, "environment has no id");

    // Empty environment (V6).
    if (env.units.empty())
        sink.raise(Severity::Warning, Category::Configuration, kEmptyUnits,
                   "environment has no units under test");

    // Per-unit: empty path (V3), duplicate path (V1), reserved role (V11).
    std::set<std::string> seen;
    for (const auto& u : env.units) {
        if (u.path.empty()) {
            sink.raise(Severity::Error, Category::Configuration, kEmptyUnitPath,
                       "unit has an empty path");
            continue;   // cannot meaningfully de-dup an empty path
        }
        if (!seen.insert(normalize_path(u.path)).second)
            sink.raise(Severity::Error, Category::Configuration, kDuplicateUnit,
                       "duplicate unit path: " + u.path);
        // P1 Stage 1 (Functional Spec 6.1): the role set is now defined. A value outside it is an
        // unknown role -> Warning. Valid roles (UUT / StubbedDependent / DontStub) are clean.
        // (Supersedes P0's behaviour of flagging any non-UUT role as Info.)
        if (!is_valid_role(u.role))
            sink.raise(Severity::Warning, Category::Configuration, kInvalidRole,
                       "unit has an unknown role: " + u.role);
    }

    // Define syntax (V4).
    for (const auto& d : env.search_list.defines)
        if (!valid_define(d))
            sink.raise(Severity::Warning, Category::Configuration, kMalformedDefine,
                       "malformed define: " + d);

    // --- Stub decisions (P1 Stage 2), Tier-1 STRUCTURAL only. -------------------------------------
    // No function-existence, dependency, proposal, or dangling checks (those need analysis - later).
    std::map<std::string, std::string> role_of;   // unit path -> role, to spot DontStub conflicts
    for (const auto& u : env.units) role_of.emplace(u.path, u.role);

    std::set<std::pair<std::string, std::string>> seen_decisions;   // (unit_path, function)
    for (const auto& sd : env.stub_decisions) {
        if (sd.unit_path.empty() || sd.function.empty()) {          // missing required identity member
            sink.raise(Severity::Error, Category::Configuration, kDecisionMalformed,
                       "stub decision has an empty unit_path or function");
            continue;   // nothing else is meaningful on a malformed decision
        }
        if (!seen_decisions.insert({sd.unit_path, sd.function}).second)   // duplicate identity
            sink.raise(Severity::Warning, Category::Configuration, kDecisionDuplicate,
                       "duplicate stub decision: " + sd.unit_path + "::" + sd.function);
        if (!is_valid_state(sd.state))                             // invalid enum/state
            sink.raise(Severity::Warning, Category::Configuration, kDecisionBadState,
                       "stub decision has an invalid state: " + sd.state);
        auto it = role_of.find(sd.unit_path);
        if (it == role_of.end())                                   // unit not in the environment
            sink.raise(Severity::Error, Category::Configuration, kDecisionUnitMissing,
                       "stub decision references a unit not in the environment: " + sd.unit_path);
        else if (it->second == std::string(kRoleDontStub))         // contradiction with the unit's role
            sink.raise(Severity::Warning, Category::Configuration, kDecisionDontStub,
                       "stub decision on a DontStub unit: " + sd.unit_path);
    }

    // --- Compiler configuration (P2 Stage A), Tier-1 STRUCTURAL only. ------------------------------
    // No toolchain probing, no engine, no machine-local lookup (those are P3).
    const CompilerConfiguration& cc = env.compiler;
    const bool has_settings = !cc.flags.empty() || !(cc.target == TargetModel{});
    if (cc.profile.empty()) {
        if (has_settings)                                          // flags/target but no profile
            sink.raise(Severity::Warning, Category::Configuration, kCompilerMalformed,
                       "compiler configuration has flags or target settings but no profile");
        else                                                       // nothing configured (advisory)
            sink.raise(Severity::Warning, Category::Configuration, kCompilerMissing,
                       "no compiler configured (environment is not yet buildable)");
    }
    if (cc.target.int_bits < 0 || cc.target.long_bits < 0
        || cc.target.long_long_bits < 0 || cc.target.pointer_bits < 0)
        sink.raise(Severity::Warning, Category::Configuration, kCompilerMalformed,
                   "compiler configuration has a negative target word size");

    // --- Coverage configuration (P2 Stage B), Tier-1 STRUCTURAL only. ------------------------------
    // No instrumentation, no engine, no coverage generation (those are P3).
    if (!is_valid_coverage_kind(env.coverage.kind))
        sink.raise(Severity::Warning, Category::Configuration, kCoverageBadKind,
                   "unknown coverage kind: " + env.coverage.kind);
    for (const auto& ex : env.coverage.exclusions)
        if (ex.empty())
            sink.raise(Severity::Warning, Category::Configuration, kCoverageBadExclusion,
                       "coverage configuration has an empty exclusion pattern");
}

void validate(const TestEnvironment& env, const DependencyFacts& facts, core::DiagnosticSink& sink) {
    validate(env, sink);                 // Tier-1 first (reused, unchanged)
    if (facts.empty()) return;           // Tier-2 needs analysis facts; empty => nothing to check

    // Which units analysis actually covered. Used so we only assert about units analysis has seen
    // (absence of a unit from the facts means "not analyzed", NOT "defines nothing").
    const std::set<std::string> covered(facts.units.begin(), facts.units.end());

    // 0020: dangling / stale stub decision - the named function is not among the unit's functions,
    // for a unit analysis DID cover. (Malformed decisions are already Tier-1; skip them here.)
    for (const auto& sd : env.stub_decisions) {
        if (sd.unit_path.empty() || sd.function.empty()) continue;
        if (covered.find(sd.unit_path) == covered.end()) continue;   // unit not analyzed -> can't assert
        bool found = false;
        if (auto it = facts.functions.find(sd.unit_path); it != facts.functions.end())
            for (const auto& fn : it->second) if (fn == sd.function) { found = true; break; }
        if (!found)
            sink.raise(Severity::Warning, Category::Configuration, kDecisionDangling,
                       "stub decision names a function analysis does not find: "
                           + sd.unit_path + "::" + sd.function);
    }

    // 0021: a Unit Under Test that analysis shows defines no functions.
    for (const auto& u : env.units) {
        if (u.role != std::string(kRoleUUT)) continue;
        if (covered.find(u.path) == covered.end()) continue;         // not analyzed -> can't assert
        auto it = facts.functions.find(u.path);
        if (it == facts.functions.end() || it->second.empty())
            sink.raise(Severity::Warning, Category::Configuration, kUutNoFunctions,
                       "unit under test defines no functions per analysis: " + u.path);
    }

    // 0022: referenced functions defined by no unit -> they will be prototype-stubbed (Info). Sorted
    // and de-duplicated for deterministic output.
    std::set<std::string> unresolved;
    for (const auto& [unit, symbols] : facts.references)
        for (const auto& s : symbols)
            if (facts.defining_unit.find(s) == facts.defining_unit.end())
                unresolved.insert(s);
    for (const auto& s : unresolved)
        sink.raise(Severity::Info, Category::Configuration, kUnresolvedRef,
                   "referenced function is not defined by any unit (will be prototype-stubbed): " + s);
}

}  // namespace cdi::product
