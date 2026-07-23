#include "engine/engine_facade.h"
#include "engine/translation_unit_provider.h"
#include "profile/compiler_driver.h"
#include "profile/preprocessor_invoker.h"

#include "candoit_abi.h"   // CDI_CAP_* bit values (single source of truth)

#include "analysis/program_analyzer.h"
#include "analysis/program_model.h"
#include "semantic/semantic_model.h"
#include "core/arena.h"
#include "core/diagnostic.h"
#include "core/version.h"
#include "execution/backend_manager.h"
#include "execution/gcc_backend.h"
#include "execution/tasking_backend.h"
#include "analysis/declaration_origin.h"
#include "frontend/parser.h"
#include "frontend/preprocessor.h"
#include "frontend/source_manager.h"
#include "frontend/source_mapper.h"
#include "coverage/coverage_model.h"
#include "coverage/coverage_report.h"
#include "coverage/instrumentor.h"
#include "generation/c_printer.h"
#include "generation/harness_generator.h"
#include "strategy/strategy_engine.h"
#include "testmodel/builder.h"
#include "testmodel/identity.h"
#include "testmodel/renderer.h"
#include "profile/standard_c_profile.h"
#include "profile/standard_headers.h"
#include "profile/tasking_profile.h"
#include "profile/compiler_registry.h"
#include "semantic/analyzer.h"
#include "testmodel/host_backend.h"
#include "testmodel/oracle_engine.h"
#include "testmodel/serialization.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace cdi::engine {

namespace {

unsigned caps_bits(const testmodel::BackendCapabilities& c) {
    unsigned b = 0;
    if (c.build)    b |= CDI_CAP_BUILD;
    if (c.execute)  b |= CDI_CAP_EXECUTE;
    if (c.oracle)   b |= CDI_CAP_ORACLE;
    if (c.coverage) b |= CDI_CAP_COVERAGE;
    return b;
}

BackendEntry describe(testmodel::IExecutionBackend& b) {
    return BackendEntry{b.id(), b.name(), b.version(), b.available(), caps_bits(b.capabilities())};
}

}  // namespace

const std::vector<ProfileEntry>& Facade::profiles() {
    if (!profiles_built_) {
        // The real compiler profiles the engine knows about.
        profile::StandardCProfile std_c;
        profile::TASKINGProfile tasking;
        profiles_.push_back({std::string(std_c.id()), "Standard C (host reference)"});
        profiles_.push_back({std::string(tasking.id()), "TASKING VX-toolset (TriCore tc1.8)"});
        profiles_built_ = true;
    }
    return profiles_;
}

const std::vector<BackendEntry>& Facade::backends() {
    if (!backends_built_) {
        // The real execution backends (M17 platform). Discovery probes toolchains ONCE.
        testmodel::HostMsvcBackend host;
        execution::GccBackend gcc;
        execution::TaskingBackend tasking;
        backends_.push_back(describe(host));
        backends_.push_back(describe(gcc));
        backends_.push_back(describe(tasking));
        backends_built_ = true;
    }
    return backends_;
}

const char* Facade::engine_version() const noexcept { return core::version_string(); }

const char* Facade::build_config() const noexcept {
#if defined(CDI_DEBUG) && CDI_DEBUG
    return "debug";
#else
    return "release";
#endif
}

bool project_create(const std::string& name, const std::string& source_unit,
                    testmodel::TestProject& out) {
    out = testmodel::TestProject{};
    out.name = name;
    out.source_unit = source_unit.empty() ? "cut.c" : source_unit;
    return true;
}

bool project_open(const std::string& path, testmodel::TestProject& out, std::string& error) {
    std::ifstream f(path, std::ios::binary);
    if (!f) { error = "cannot open file: " + path; return false; }
    std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return testmodel::deserialize(text, out, error);
}

namespace {

std::string base_name(const std::string& p) {
    std::size_t s = p.find_last_of("/\\");
    return s == std::string::npos ? p : p.substr(s + 1);
}
std::string dir_name(const std::string& p) {
    std::size_t s = p.find_last_of("/\\");
    return s == std::string::npos ? std::string(".") : p.substr(0, s);
}
bool type_is_void(const frontend::Type* t) {
    return t && t->kind == frontend::TypeKind::Builtin && (t->builtin & frontend::BT_void);
}

// The target's own <stdint.h>/<stddef.h>/<stdbool.h>, materialised on disk once per profile.
//
// They must be REAL files rather than in-memory buffers: this same directory is later handed to
// a real compiler when the harness is built, and a compiler cannot read our buffers. The text is
// generated from the profile's resolved ABI, so the widths are the target's, never the host's.
//
// Without these, `uint16_t` never resolves, every field typed with it is an unresolvable
// typedef, and the Strategy Engine (correctly) refuses to drive what it cannot resolve - which
// silently reduced whole functions to a single "nominal" test.
const std::string& profile_include_dir(const cdi::profile::CompilerProfile& prof) {
    static std::mutex m;
    static std::map<std::string, std::string> cache;   // profile id -> directory
    std::lock_guard<std::mutex> lock(m);

    const std::string id(prof.id());
    if (auto it = cache.find(id); it != cache.end()) return it->second;

    std::error_code ec;
    std::filesystem::path dir =
        std::filesystem::temp_directory_path(ec) / "candoit" / "profile_include" / id;
    std::filesystem::create_directories(dir, ec);
    for (const auto& h : cdi::profile::standard_headers(prof.default_abi())) {
        std::ofstream f(dir / h.name, std::ios::binary | std::ios::trunc);
        f << h.text;
    }
    return cache.emplace(id, dir.string()).first->second;
}

// ADR-017 M5: the current preprocess path, behind the TranslationUnitProvider seam. This is the
// EXACT block the three call sites used inline (load -> set up preprocessor with the file's dir,
// the project include dirs, and the profile's generated standard headers, then run). It does not
// parse; the caller parses `tokens`. The preprocessor is kept alive in `backing` so the tokens'
// text (arena/interned) survives until the caller finishes parsing - as it did when `pp` was a
// local that outlived the Parser.
class RenderedProvider final : public ITranslationUnitProvider {
public:
    RenderedProvider(const profile::CompilerProfile& prof, core::DiagnosticSink& diag)
        : prof_(prof), diag_(diag) {}

    TranslationUnit obtain(frontend::SourceManager& sm, const std::string& path,
                           const std::vector<std::string>& include_dirs) override {
        TranslationUnit out;
        auto id = sm.load_file(path);
        if (!id) { out.status = TranslationUnit::Status::LoadFailed; return out; }
        out.file = id.value();

        auto pp = std::make_shared<frontend::Preprocessor>(sm, &prof_, diag_);
        pp->add_quote_dir(dir_name(path));            // "..." : the file's own directory first
        for (const std::string& inc : include_dirs) {
            pp->add_quote_dir(inc);
            pp->add_system_dir(inc);                  // <...> and -I search
        }
        pp->add_system_dir(profile_include_dir(prof_));  // the target's own standard headers, last
        pp->seed_predefined();
        if (!pp->set_main_file(out.file)) {
            out.status = TranslationUnit::Status::PreprocessFailed;
            return out;
        }
        out.tokens  = pp->run();
        out.backing = std::move(pp);   // keep the token-backing memory alive past this call
        out.status  = TranslationUnit::Status::Ok;
        return out;
    }

private:
    const profile::CompilerProfile& prof_;
    core::DiagnosticSink&           diag_;
};

// ADR-017 M6: the compiler-driven path. Runs the real compiler's -E (CompilerDriver +
// PreprocessorInvoker) to produce a .i, then tokenises THAT. The .i is already fully preprocessed,
// so this preprocessor pass seeds NO macros and adds NO include dirs - it only lexes and captures
// linemarkers. Parsing stays at the call site (with the profile), exactly as for RenderedProvider.
// SourceMapper is intentionally NOT wired here (M6 scope); linemarkers are captured but unused.
class CompilerPreprocessedProvider final : public ITranslationUnitProvider {
public:
    CompilerPreprocessedProvider(std::string compiler_path, std::string temp_dir,
                                 core::DiagnosticSink& diag)
        : compiler_path_(std::move(compiler_path)), temp_dir_(std::move(temp_dir)), diag_(diag) {}

    TranslationUnit obtain(frontend::SourceManager& sm, const std::string& path,
                           const std::vector<std::string>& include_dirs) override {
        TranslationUnit out;

        // 1. Real compiler -E -> .i. The .i inlines all headers, so no profile include dir here.
        profile::PreprocessorInvoker invoker(driver_, compiler_path_);
        profile::PreprocessJob job;
        job.source_path  = path;
        job.include_dirs = include_dirs;
        job.output_dir   = temp_dir_;
        const profile::PreprocessResult pr = invoker.run(job);
        if (!pr.ok) { out.status = TranslationUnit::Status::PreprocessFailed; return out; }

        // 2. Load + tokenise the .i. Empty preprocessor (nullptr profile, no seed, no dirs): the
        //    .i has no #include/#define/#if left to act on - only linemarkers, which M3 captures.
        auto id = sm.load_file(pr.output_path);
        if (!id) { out.status = TranslationUnit::Status::LoadFailed; return out; }
        out.file = id.value();

        auto pp = std::make_shared<frontend::Preprocessor>(sm, nullptr, diag_);
        if (!pp->set_main_file(out.file)) {
            out.status = TranslationUnit::Status::PreprocessFailed;
            return out;
        }
        out.tokens  = pp->run();
        out.backing = std::move(pp);
        out.status  = TranslationUnit::Status::Ok;
        return out;
    }

private:
    profile::GccDriver    driver_;
    std::string           compiler_path_;
    std::string           temp_dir_;
    core::DiagnosticSink&  diag_;
};

// Select the active provider from the environment, with NO machine-specific assumptions:
//   CDI_HOST_GCC present -> CompilerPreprocessedProvider (run that compiler's -E on the source)
//   CDI_HOST_GCC absent  -> RenderedProvider (our own preprocessor - the default/fallback)
// The compiler path is taken verbatim from CDI_HOST_GCC; nothing is hardcoded. Real BuildCapture
// config is a later milestone; this env selector is the minimal cut-over mechanism.
std::unique_ptr<ITranslationUnitProvider> make_tu_provider(const profile::CompilerProfile& prof,
                                                           core::DiagnosticSink& diag) {
    if (const char* gcc = std::getenv("CDI_HOST_GCC"); gcc && *gcc) {
        const char* tmp = std::getenv("TEMP");
        std::string temp_dir = (tmp ? std::string(tmp) : std::string(".")) + "/cdi_i";
        std::error_code ec; std::filesystem::create_directories(temp_dir, ec);
        return std::make_unique<CompilerPreprocessedProvider>(std::string(gcc), temp_dir, diag);
    }
    return std::make_unique<RenderedProvider>(prof, diag);
}

// ADR-018 M6.5: attribute each declaration to its origin file via the M4 SourceMapper, then
// classify it as the USER'S PROGRAM (a file under one of the project's own directories) or the
// TOOLCHAIN (anything else - compiler/system headers). Analysis drops the Toolchain ones.
//
// On the rendered path the preprocessor emits no GNU linemarkers, so the SourceMapper is empty,
// every map() is Unknown, and nothing is filtered - behaviour is unchanged where attribution does
// not apply. The classification is structural (is the file inside the user's project?), not a name
// or compiler heuristic.
class EngineOriginAttributor final : public analysis::IOriginAttributor {
public:
    EngineOriginAttributor(const frontend::SourceManager& sm, core::FileId i_file,
                           const std::vector<frontend::LineMarker>& markers,
                           std::vector<std::string> project_roots)
        : mapper_(sm, i_file, markers), roots_(std::move(project_roots)) {
        for (std::string& r : roots_) r = normalize(r);
    }

    analysis::DeclarationOrigin attribute(const semantic::Symbol* sym) const override {
        analysis::DeclarationOrigin o;
        if (!sym || !sym->decl) return o;                       // no declaration -> Unknown (keep)
        const frontend::OriginalLocation loc = mapper_.map(sym->decl->span.byte_start);
        if (!loc.known()) return o;                             // no linemarker (rendered) -> keep
        o.file = loc.file;
        o.kind = under_project(loc.file) ? analysis::DeclarationOrigin::Kind::UserProgram
                                         : analysis::DeclarationOrigin::Kind::Toolchain;
        return o;
    }

private:
    static std::string normalize(std::string s) {
        // Case-fold and fold every run of separators to one '/'. Linemarker paths are C-escaped
        // (`C:\\Users\\...`), so a naive `\`->`/` would yield `C://Users`; collapsing runs makes
        // the escaped-double and the native-single forms compare equal.
        std::string out;
        out.reserve(s.size());
        for (char c : s) {
            if (c == '\\' || c == '/') { if (out.empty() || out.back() != '/') out.push_back('/'); }
            else out.push_back(static_cast<char>(std::tolower((unsigned char)c)));
        }
        return out;
    }
    bool under_project(std::string_view file) const {
        const std::string f = normalize(std::string(file));
        for (const std::string& r : roots_)
            if (!r.empty() && f.rfind(r, 0) == 0) return true;
        return false;
    }
    frontend::SourceMapper   mapper_;
    std::vector<std::string> roots_;
};

// Build an attributor for a translation unit: project roots = the project's include dirs + the
// source file's own directory; markers = those the preprocessor captured for this TU.
EngineOriginAttributor make_attributor(const frontend::SourceManager& sm, const TranslationUnit& tud,
                                       const std::string& source_path,
                                       const std::vector<std::string>& include_dirs) {
    std::vector<std::string> roots = include_dirs;
    roots.push_back(dir_name(source_path));
    static const std::vector<frontend::LineMarker> kNone;
    const std::vector<frontend::LineMarker>& markers = tud.backing ? tud.backing->line_markers() : kNone;
    return EngineOriginAttributor(sm, tud.file, markers, std::move(roots));
}

}  // namespace

// The analysis profile, resolved through the registry rather than constructed directly.
//
// WHY THIS EXISTS. project_analyze() and plan_function() previously did
// `profile::TASKINGProfile prof;` inline, which bypassed CompilerRegistry - the very component
// whose contract says "adding a compiler is one more line here; no switch anywhere branches on
// compiler name" (ADR-001). Going through the registry restores that: the id is the only
// compiler-specific token left in this file, and giving the caller a say later becomes a
// parameter change here rather than an engine rewrite.
//
// BEHAVIOUR IS UNCHANGED TODAY: the id resolved is still TASKING, so every project analyses
// exactly as before. Selecting a profile per project is deliberately NOT introduced here.
namespace {

constexpr const char* kDefaultProfileId = "tasking/tc1.8";

const cdi::profile::CompilerProfile& analysis_profile() {
    static const std::unique_ptr<cdi::profile::CompilerRegistry> registry =
        cdi::profile::CompilerRegistry::create_default();
    static const cdi::profile::CompilerProfile* resolved =
        registry->find_profile(kDefaultProfileId);

    // The registry is built by create_default(), which registers this profile unconditionally,
    // so a miss would mean the registry and this constant have drifted apart.
    if (resolved == nullptr) {
        static const cdi::profile::TASKINGProfile fallback;
        return fallback;
    }

    return *resolved;
}


// Bridge the parser's own failure record into the diagnostic sink.
//
// WHY THIS IS A BRIDGE AND NOT A PARSER CHANGE. Parser::fail() already builds a full
// ParseFailure - kind, message, offending token, span - and even refines the classification by
// consulting the compiler profile. It then recovers via sync_to_declaration() and carries on.
// All of that is deliberate and untouched here. What was missing is that `failures()` was never
// read: the parser holds a DiagnosticSink and raises into it exactly zero times, so a file the
// parser could not understand reported as Clean.
//
// SEVERITY IS Error FOR EVERY KIND, because recovery SKIPS the offending declaration. A skipped
// declaration is a function missing from the analysis - silently incomplete results are precisely
// what a certification tool must never present as success.
//
// CATEGORY IS ATTRIBUTED TO THE REAL CAUSE rather than blanket-Parse: a token stream that is
// wrong because preprocessing was wrong is a Preprocess problem, and a broken internal invariant
// is ours (Internal).
void raise_parse_failures(const frontend::Parser& parser, core::DiagnosticSink& diag) {
    constexpr core::DiagCode kParseError{"CDI-PARSE-0001"};
    constexpr core::DiagCode kParseInternal{"CDI-PARSE-0002"};
    constexpr core::DiagCode kParsePreprocess{"CDI-PARSE-0003"};

    for (const frontend::ParseFailure& f : parser.failures()) {
        core::Category cat = core::Category::Parse;
        core::DiagCode code = kParseError;

        switch (f.kind) {
            case frontend::FailKind::ParserBug:
                cat = core::Category::Internal;
                code = kParseInternal;
                break;
            case frontend::FailKind::PreprocessorIssue:
                cat = core::Category::Preprocess;
                code = kParsePreprocess;
                break;
            case frontend::FailKind::UnsupportedGrammar:
            case frontend::FailKind::UnsupportedExtension:
            case frontend::FailKind::UnsupportedAttribute:
                break;   // Parse, the default
        }

        std::string message = f.message;
        if (!f.near_text.empty()) {
            message += " near '";
            message.append(f.near_text);
            message += "'";
        }

        diag.raise(core::Severity::Error, cat, code, std::move(message), f.span);
    }
}

// Report headers the preprocessor could not find. WARNING, not error, and deliberately so: the
// preprocessor continues past an unresolved include, so the analysis is degraded but still
// useful. Aborting would turn a configuration problem into a total loss of results.
//
// The preprocessor has always counted these; nothing ever read them. That silence is why a
// misconfigured project looked identical to a correct one - and why most of the parse errors on a
// real corpus had no visible cause.
void raise_unresolved_includes(const TranslationUnit& tu, core::DiagnosticSink& diag) {
    // NOT CDI-PP-0001/0002: those are already taken by the preprocessor's own #error and
    // #warning directives (preprocessor.cpp). Reusing one made an unresolved include
    // indistinguishable from a deliberate #error when grouping diagnostics by code.
    constexpr core::DiagCode kUnresolvedInclude{"CDI-PP-0003"};

    if (!tu.backing) {
        return;
    }

    for (const std::string& header : tu.backing->stats().unresolved_headers) {
        // No span: the stats record which header was not found, not where it was included from.
        // Reporting a fabricated location would be worse than reporting none.
        diag.raise(core::Severity::Warning, core::Category::Preprocess, kUnresolvedInclude,
                   "cannot find include '" + header + "'");
    }
}

}  // namespace

bool project_analyze(const std::vector<std::string>& sources,
                     const std::vector<std::string>& include_dirs,
                     std::vector<AnalyzedFunction>& out_functions,
                     AnalysisSummary& out_summary,
                     std::vector<DependencyRef>& out_deps,
                     std::vector<ComplexFunction>& out_complex,
                     std::vector<GlobalVar>& out_globals,
                     std::vector<TypeInfo>& out_types,
                     std::string& error) {
    using namespace cdi::frontend;
    out_functions.clear();
    out_summary = AnalysisSummary{};
    out_deps.clear();
    out_complex.clear();
    out_globals.clear();
    out_types.clear();
    const profile::CompilerProfile& prof = analysis_profile();

    // De-dup across translation units (shared headers re-parse the same globals/tags/typedefs).
    std::unordered_set<std::string> fn_seen, glob_seen, struct_seen, enum_seen, typedef_seen, extglob_seen;
    std::unordered_map<std::string, DependencyRef> dep_map;   // external function name -> aggregate

    auto classify = [](const analysis::External& ex) -> DepOrigin {
        if (ex.name.rfind("Ifx", 0) == 0 || ex.name.rfind("IfxLld", 0) == 0) return DepOrigin::iLLD;
        switch (ex.origin) {
            case analysis::External::Origin::StdLib:    return DepOrigin::StdLib;
            case analysis::External::Origin::Toolchain: return DepOrigin::Toolchain;
            case analysis::External::Origin::Project:   return DepOrigin::Project;
            default:                                    return DepOrigin::Unknown;
        }
    };

    // ONE sink for the whole analysis, not one per file.
    //
    // The preprocessor, parser and semantic analyzer have always written diagnostics; the sink
    // used to be declared inside this loop, so every file's findings were accumulated and then
    // destroyed at the end of its iteration - never read. A caller therefore could not tell a
    // clean parse from a failed one. Hoisting it aggregates the project's diagnostics so their
    // severities can be reported. The sink is bounded (kMaxStored) and reports truncation.
    core::DiagnosticSink diag;

    for (const std::string& path : sources) {
        auto arena = std::make_unique<core::Arena>();
        SourceManager sm;
        semantic::SemanticModel sema;
        analysis::ProgramModel prog;

        // Load the translation unit from disk by its real path so that #include directives
        // resolve headers relative to the file and the configured search dirs. Without this
        // (and the include dirs below) everything declared in headers - most structs, enums,
        // typedefs, and many prototypes - is invisible to the analysis.
        // ADR-017 M5: obtain the TU through the provider seam (RenderedProvider = current path).
        auto provider = make_tu_provider(prof, diag);
        TranslationUnit tud = provider->obtain(sm, path, include_dirs);
        if (tud.status == TranslationUnit::Status::LoadFailed) {
            error = "cannot read source: " + path; continue;
        }
        if (tud.status == TranslationUnit::Status::PreprocessFailed) {
            error = "cannot open source: " + path; continue;
        }
        raise_unresolved_includes(tud, diag);

        Parser parser(tud.tokens, &prof, *arena, diag);
        Decl* tu = parser.parse_translation_unit();
        raise_parse_failures(parser, diag);
        semantic::Analyzer az(&prof, diag); az.analyze(tu, sema);
        EngineOriginAttributor attr = make_attributor(sm, tud, path, include_dirs);
        analysis::ProgramAnalyzer pa(sema); pa.analyze(tu, prog, &attr);
        ++out_summary.translation_units;

        // Functions (defined here) + complexity.
        for (const analysis::FunctionInfo& fn : prog.functions) {
            if (!fn.sym || !fn.defined) continue;
            std::string name(fn.sym->name);
            // Direct recursion: the function calls itself.
            for (const cdi::semantic::Symbol* c : fn.direct_callees)
                if (c == fn.sym) { ++out_summary.recursive_functions; break; }
            if (!fn_seen.insert(name).second) continue;   // already seen in another TU

            AnalyzedFunction af;
            af.name = name;
            // Attribute the function to the file it is DEFINED in, not to the translation unit
            // that happened to parse it first. Headers full of static-inline functions (iLLD)
            // are pulled into many TUs; blaming the includer would credit adc.c with ~150
            // functions it does not contain.
            af.file = base_name(path);
            if (fn.sym->decl && sm.has(fn.sym->decl->span.file))
                if (const SourceFile* sf = sm.get(fn.sym->decl->span.file)) {
                    af.file = base_name(sf->path);

                    // DERIVE the line here rather than reading it off the span.
                    //
                    // Token spans deliberately carry BYTE OFFSETS ONLY - "line numbers are not
                    // authoritative inside the frontend ... the query is always a byte offset"
                    // (source_mapper.h, ADR-017 M4). SourceManager::line_col is the authoritative
                    // derivation because it scans the buffer. So `span.start_line` is 0 by design
                    // everywhere, and every consumer is expected to resolve on demand; this is
                    // the point of consumption, so it resolves here.
                    core::SourceSpan span = fn.sym->decl->span;
                    sm.resolve_lines(span);
                    af.line = span.start_line;
                    af.column = span.start_col;
                }
            const Type* ft = fn.sym->type;
            const Type* ret = (ft && ft->kind == TypeKind::Function) ? ft->inner : nullptr;
            af.return_type = ret ? generation::format_type(ret) : "void";
            if (ft && ft->kind == TypeKind::Function)
                for (const Decl* p : ft->params) {
                    if (!p->type || type_is_void(p->type)) continue;
                    FunctionParam fp;
                    fp.name = p->name.empty() ? "" : std::string(p->name);
                    fp.type = generation::format_type(p->type);
                    fp.is_pointer = (p->type->kind == TypeKind::Pointer);
                    af.params.push_back(std::move(fp));
                }
            // Internal linkage. The field, the ABI slot and the CLI column all existed; nothing
            // ever computed it, so every function in every corpus reported external linkage.
            //
            // It is not cosmetic. A `static` function is not callable from a separate driver
            // translation unit, so linkage decides whether a harness can reach the unit under test
            // at all, and certification reporting distinguishes public API from internal helpers.
            // Reporting all 11 of timers.c's `prv*` helpers as externally linkable is wrong in a
            // way that silently misleads both.
            af.is_static = fn.decl && (fn.decl->storage & frontend::StorageBits::SC_static) != 0;

            af.reads_globals  = (unsigned)fn.reads_globals.size();
            af.writes_globals = (unsigned)fn.writes_globals.size();
            af.calls          = (unsigned)fn.direct_callees.size();
            for (const cdi::semantic::Symbol* c : fn.direct_callees)
                if (c) af.callees.push_back(std::string(c->name));
            out_functions.push_back(std::move(af));

            // Call-graph edge counts, accumulated once per DISTINCT function (headers that
            // define static-inline functions are re-parsed in every includer; summing raw
            // per-TU stats would multiply those by the include count).
            out_summary.direct_calls += (unsigned)fn.direct_callees.size();
            // INDIRECT and UNRESOLVED are reported separately: one describes the code (it calls
            // through pointers), the other describes our analysis (we could not resolve a plain
            // name, usually a wrong include path). See CallSite::unresolved.
            for (const analysis::CallSite& cs : fn.call_sites) {
                if (cs.unresolved)   ++out_summary.unresolved_calls;
                else if (cs.indirect) ++out_summary.indirect_calls;
            }

            // Cyclomatic complexity = edges - nodes + 2 (single-component CFG).
            unsigned cyc = 1;
            if (fn.has_cfg && fn.cfg.block_count() > 0) {
                long e = (long)fn.cfg.edge_count(), n = (long)fn.cfg.block_count();
                long v = e - n + 2; cyc = v < 1 ? 1 : (unsigned)v;
            }
            out_complex.push_back(ComplexFunction{name, (unsigned)fn.direct_callees.size(), cyc});
        }

        // Global variables (distinct by name) + the list.
        for (const analysis::GlobalInfo& gi : prog.globals)
            if (gi.sym && glob_seen.insert(std::string(gi.sym->name)).second) {
                ++out_summary.globals;
                GlobalVar gv;
                gv.name = std::string(gi.sym->name);
                gv.type = gi.sym->type ? generation::format_type(gi.sym->type) : "";
                gv.defined = gi.defined;
                gv.readers = (unsigned)gi.readers.size();
                gv.writers = (unsigned)gi.writers.size();
                out_globals.push_back(std::move(gv));
            }

        // External dependencies. Every external function is a stub the harness must provide, so
        // capture its signature (from the prototype the TU saw) the first time we meet it.
        for (const analysis::External& ex : prog.externals) {
            if (ex.kind == analysis::External::Kind::Function) {
                std::string nm(ex.name);
                DependencyRef& d = dep_map[nm];
                d.name = nm; d.ref_count += (unsigned)ex.ref_count; d.origin = classify(ex); d.is_function = true;
                if (!d.signature_known && ex.sym) {
                    const Type* ft = ex.sym->type;
                    if (ft && ft->kind == TypeKind::Function) {
                        d.signature_known = true;
                        d.return_type = ft->inner ? generation::format_type(ft->inner) : "void";
                        for (const Decl* p : ft->params) {
                            if (!p->type || type_is_void(p->type)) continue;
                            FunctionParam fp;
                            fp.name = p->name.empty() ? "" : std::string(p->name);
                            fp.type = generation::format_type(p->type);
                            fp.is_pointer = (p->type->kind == TypeKind::Pointer);
                            d.params.push_back(std::move(fp));
                        }
                    }
                    // Declaring header: where the prototype was written.
                    if (ex.sym->decl && sm.has(ex.sym->decl->span.file))
                        if (const SourceFile* sf = sm.get(ex.sym->decl->span.file))
                            d.file = base_name(sf->path);
                }
            } else {
                if (extglob_seen.insert(std::string(ex.name)).second) ++out_summary.external_globals;
            }
        }

        // Struct/union and enum definitions + the type list.
        if (semantic::Scope* fs = sema.file_scope()) {
            for (const auto& kv : fs->tags) {
                const semantic::Symbol* tag = kv.second;
                if (!tag) continue;
                // A tag symbol is discriminated by its SymbolKind; its fields/enumerators live
                // in members->members_in_order (populated only when the tag has a body).
                unsigned members = tag->members ? (unsigned)tag->members->members_in_order.size() : 0u;
                using semantic::SymbolKind;
                if (tag->kind == SymbolKind::Enum) {
                    if (enum_seen.insert(kv.first).second) { ++out_summary.enums; out_types.push_back(TypeInfo{kv.first, 2, members}); }
                } else if (tag->kind == SymbolKind::Union) {
                    if (struct_seen.insert(kv.first).second) { ++out_summary.structs; out_types.push_back(TypeInfo{kv.first, 1, members}); }
                } else if (tag->kind == SymbolKind::Struct) {
                    if (struct_seen.insert(kv.first).second) { ++out_summary.structs; out_types.push_back(TypeInfo{kv.first, 0, members}); }
                }
            }
            // Typedefs (ordinary namespace), classified by what they actually alias. The
            // dominant embedded idiom is the ANONYMOUS tag - `typedef enum { .. } state_e;`
            // declares no tag, so the type exists only under its typedef name. Reporting those
            // as "typedef" would leave the enum/struct views nearly empty on any codebase
            // written in that style. Named aliases (`typedef struct Foo Foo;`) collapse into
            // the tag entry via the shared *_seen sets.
            for (const auto& kv : fs->ordinary) {
                const semantic::Symbol* s = kv.second;
                if (!s || s->kind != cdi::semantic::SymbolKind::Typedef) continue;
                const Type* t = s->type;
                if (t && t->kind == TypeKind::Tag && t->tag != TagKind::None) {
                    unsigned members = 0;
                    if (!t->name.empty())
                        if (const semantic::Symbol* tg = fs->find_tag_local(t->name))
                            if (tg->members) members = (unsigned)tg->members->members_in_order.size();
                    if (members == 0 && t->tag_def) members = (unsigned)t->tag_def->children.size();
                    if (t->tag == TagKind::Enum) {
                        if (enum_seen.insert(kv.first).second) { ++out_summary.enums; out_types.push_back(TypeInfo{kv.first, 2, members}); }
                    } else {
                        unsigned k = (t->tag == TagKind::Union) ? 1u : 0u;
                        if (struct_seen.insert(kv.first).second) { ++out_summary.structs; out_types.push_back(TypeInfo{kv.first, k, members}); }
                    }
                    continue;
                }
                if (typedef_seen.insert(kv.first).second) { ++out_summary.typedefs; out_types.push_back(TypeInfo{kv.first, 3, 0}); }
            }
        }

    }

    out_summary.functions = (unsigned)out_functions.size();
    // The project's own functions are the distinct defined functions (each counted once,
    // regardless of how many TUs re-parse its declaring header).
    out_summary.project_functions = out_summary.functions;

    // Who calls each external: the stub's callers. direct_callees is already unique per
    // function, so a name can appear at most once per caller.
    for (const AnalyzedFunction& f : out_functions)
        for (const std::string& callee : f.callees) {
            auto it = dep_map.find(callee);
            if (it != dep_map.end()) it->second.callers.push_back(f.name);
        }

    // Reachability over the cross-TU call graph: entry points are the defined functions that
    // nothing else calls (in-degree 0 - the same roots the Call Graph tab shows); follow direct
    // edges from there into other defined functions.
    {
        std::unordered_map<std::string, const AnalyzedFunction*> by_name;
        for (const AnalyzedFunction& f : out_functions) by_name[f.name] = &f;
        std::unordered_set<std::string> called;       // has at least one caller among defined fns
        for (const AnalyzedFunction& f : out_functions)
            for (const std::string& callee : f.callees)
                if (by_name.count(callee)) called.insert(callee);
        std::unordered_set<std::string> reachable;
        std::vector<std::string> work;
        for (const AnalyzedFunction& f : out_functions)
            if (!called.count(f.name) && reachable.insert(f.name).second) work.push_back(f.name);
        while (!work.empty()) {
            std::string n = std::move(work.back()); work.pop_back();
            auto it = by_name.find(n);
            if (it == by_name.end()) continue;
            for (const std::string& callee : it->second->callees)
                if (by_name.count(callee) && reachable.insert(callee).second) work.push_back(callee);
        }
        out_summary.reachable_functions = (unsigned)reachable.size();
    }
    for (auto& kv : dep_map) out_deps.push_back(std::move(kv.second));
    out_summary.external_functions = (unsigned)out_deps.size();
    out_summary.dependencies = out_summary.external_functions;
    out_summary.call_nodes = out_summary.functions + out_summary.external_functions;

    // Keep the most complex functions (by cyclomatic, then fan-out), cap the list.
    std::sort(out_complex.begin(), out_complex.end(), [](const ComplexFunction& a, const ComplexFunction& b) {
        if (a.cyclomatic != b.cyclomatic) return a.cyclomatic > b.cyclomatic;
        return a.fan_out > b.fan_out;
    });
    if (out_complex.size() > 25) out_complex.resize(25);

    // Report what the analysis actually observed. Counts only: enough for a caller to distinguish
    // "clean", "completed with warnings" and "completed with errors" without carrying every record
    // across the boundary. The individual diagnostics remain available in the sink for a later,
    // larger surface.
    out_summary.diag_hint      = (unsigned)diag.count(core::Severity::Hint);
    out_summary.diag_info      = (unsigned)diag.count(core::Severity::Info);
    out_summary.diag_warning   = (unsigned)diag.count(core::Severity::Warning);
    out_summary.diag_error     = (unsigned)diag.count(core::Severity::Error);
    out_summary.diag_fatal     = (unsigned)diag.count(core::Severity::Fatal);
    out_summary.diag_truncated = diag.truncated() ? 1u : 0u;

    return true;
}


//==============================================================================
// M18E - the Test Plan for one function (HOW to test it, before any test exists)
//==============================================================================
bool plan_function(const std::string& unit_path,
                   const std::vector<std::string>& include_dirs,
                   const std::string& cut_name,
                   FunctionPlan& out,
                   std::string& error) {
    using namespace cdi::frontend;
    out = FunctionPlan{};
    const profile::CompilerProfile& prof = analysis_profile();

    core::DiagnosticSink diag;
    auto arena = std::make_unique<core::Arena>();
    SourceManager sm;
    semantic::SemanticModel sema;
    analysis::ProgramModel prog;

    // ADR-017 M5: obtain the TU through the provider seam (RenderedProvider = current path).
    auto provider = make_tu_provider(prof, diag);
    TranslationUnit tud = provider->obtain(sm, unit_path, include_dirs);
    if (tud.status == TranslationUnit::Status::LoadFailed) {
        error = "cannot read source: " + unit_path; return false;
    }
    if (tud.status == TranslationUnit::Status::PreprocessFailed) {
        error = "cannot preprocess: " + unit_path; return false;
    }
    Parser parser(tud.tokens, &prof, *arena, diag);
    Decl* tu = parser.parse_translation_unit();
    semantic::Analyzer az(&prof, diag); az.analyze(tu, sema);
    EngineOriginAttributor attr = make_attributor(sm, tud, unit_path, include_dirs);
    analysis::ProgramAnalyzer pa(sema); pa.analyze(tu, prog, &attr);

    analysis::FunctionInfo* cut = nullptr;
    for (auto& fn : prog.functions)
        if (fn.sym && fn.defined && fn.sym->name == cut_name) { cut = &fn; break; }
    if (cut == nullptr) {
        error = "function '" + cut_name + "' is not defined in " + base_name(unit_path);
        return false;
    }

    strategy::StrategyEngine eng(sema, prog);
    strategy::StrategyStats st{};
    strategy::TestPlan plan = eng.analyze(*cut, st);

    out.function      = plan.function;
    out.branches      = (unsigned)plan.branches;
    out.defensive_branches = (unsigned)plan.defensive_branches;
    out.defensive_loops    = (unsigned)plan.defensive_loops;
    out.loops         = (unsigned)plan.loops;
    out.switches      = (unsigned)plan.switches;
    out.boolean_exprs = (unsigned)plan.boolean_exprs;
    out.error_paths   = (unsigned)plan.error_paths;
    out.has_return    = plan.has_return;
    out.oracle_class  = strategy::to_string(plan.oracle);
    out.oracle_reason = plan.oracle_reason;
    out.global_inputs  = plan.global_inputs;
    out.global_outputs = plan.global_outputs;
    out.external_deps  = plan.external_deps;
    out.unsupported    = plan.unsupported;

    for (const auto& p : plan.parameters)
        out.params.push_back(PlannedParam{p.name, p.type_text, strategy::to_string(p.role), p.interesting_values});

    for (const auto& r : plan.requirements)
        out.requirements.push_back(PlannedRequirement{
            strategy::to_string(r.category), r.description, r.rationale,
            r.inputs, r.stubs, r.assertion, r.target, r.values});

    // Signature, rendered from the resolved type.
    {
        const Type* ft = cut->sym->type;
        std::string sig = (ft && ft->kind == TypeKind::Function && ft->inner)
                            ? generation::format_type(ft->inner) : "void";
        sig += " " + cut_name + "(";
        bool first = true;
        if (ft && ft->kind == TypeKind::Function) {
            for (const Decl* prm : ft->params) {
                if (!prm->type || type_is_void(prm->type)) continue;
                if (!first) sig += ", ";
                first = false;
                sig += generation::format_type(prm->type);
                if (!prm->name.empty()) sig += " " + std::string(prm->name);
            }
        }
        if (first) sig += "void";
        out.signature = sig + ")";
    }

    // The function's own source, sliced from its declaration span - so the engineer can read
    // the code the plan is about without leaving the tool.
    if (cut->sym->decl) {
        // A COPY, because the line numbers have to be derived before they can be read.
        //
        // Spans carry byte offsets only; `start_line` is 0 until SourceManager::resolve_lines
        // scans the buffer (see the note in the analyze path, which does this correctly). Reading
        // it raw here meant every test plan reported the function at line 0 - so the UI had no
        // location to navigate to, for any function in any file.
        core::SourceSpan sp = cut->sym->decl->span;
        if (sm.has(sp.file)) {
            sm.resolve_lines(sp);
            std::string_view text = sm.text_of(sp.file);
            if (sp.byte_end > sp.byte_start && sp.byte_end <= text.size())
                out.source = std::string(text.substr(sp.byte_start, sp.byte_end - sp.byte_start));
            if (const SourceFile* sf = sm.get(sp.file)) out.file = base_name(sf->path);
            // The slice's true first line: the viewer numbers from here, never from 1.
            out.start_line = sp.start_line;
        }
    }

    // The coverage DENOMINATORS, from the instrumentation plan rather than from the AST.
    //
    // Building the plan is cheap (it walks the body once and allocates probe ids) and it does not
    // modify anything - the instrumented text is discarded here. What survives is the honest answer
    // to "how many statements/decisions/branches/conditions does this function have", which is the
    // number a coverage report must divide by. M13 has computed this all along; nothing could reach
    // it, so the product had no coverage figure at all.
    if (cut->decl && cut->decl->body && cut->sym->decl && sm.has(cut->sym->decl->span.file)) {
        cdi::coverage::CoveragePlan cov;
        cdi::coverage::Instrumentor inst;
        const core::FileId f = cut->sym->decl->span.file;
        (void)inst.instrument(sm.text_of(f), cut->decl->body, sm, f, cov);

        out.cov_statements = (unsigned)cov.statement_count();
        out.cov_decisions  = (unsigned)cov.decisions.size();
        out.cov_conditions = (unsigned)cov.conditions.size();
        // A branch is one OUTCOME of a decision, plus each case label - which is what a branch
        // coverage report counts, and why it is not simply the number of `if`s.
        unsigned cases = 0;
        for (const auto& pt : cov.points)
            if (pt.kind == cdi::coverage::PointKind::Case) ++cases;
        out.cov_branches   = (unsigned)cov.decisions.size() * 2u + cases;
        out.cov_available  = true;
    }
    return true;
}

//==============================================================================
// M18D - test generation (everything up to, but not including, execution)
//==============================================================================
bool generate_tests(const std::string& unit_path,
                    const std::vector<std::string>& include_dirs,
                    const std::string& cut_name,
                    GeneratedTests& out,
                    std::string& error,
                    bool want_coverage) {
    using namespace cdi::frontend;
    out = GeneratedTests{};
    const profile::CompilerProfile& prof = analysis_profile();

    // The CUT's own source is embedded in the project so the harness renders standalone.
    std::ifstream f(unit_path, std::ios::binary);
    if (!f) { error = "cannot read source: " + unit_path; return false; }
    std::string cut_source((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());

    // Re-parse just this TU. Analysis discards the per-TU models (154 of them would not fit in
    // memory), and re-parsing one unit costs a fraction of a second.
    core::DiagnosticSink diag;
    auto arena = std::make_unique<core::Arena>();
    SourceManager sm;
    semantic::SemanticModel sema;
    analysis::ProgramModel prog;

    // ADR-017 M5: obtain the TU through the provider seam (RenderedProvider = current path).
    auto provider = make_tu_provider(prof, diag);
    TranslationUnit tud = provider->obtain(sm, unit_path, include_dirs);
    if (tud.status == TranslationUnit::Status::LoadFailed) {
        error = "cannot open source: " + unit_path; return false;
    }
    if (tud.status == TranslationUnit::Status::PreprocessFailed) {
        error = "cannot preprocess: " + unit_path; return false;
    }
    Parser parser(tud.tokens, &prof, *arena, diag);
    Decl* tu = parser.parse_translation_unit();
    semantic::Analyzer az(&prof, diag); az.analyze(tu, sema);
    EngineOriginAttributor attr = make_attributor(sm, tud, unit_path, include_dirs);
    analysis::ProgramAnalyzer pa(sema); pa.analyze(tu, prog, &attr);

    analysis::FunctionInfo* cut = nullptr;
    for (auto& fn : prog.functions)
        if (fn.sym && fn.defined && fn.sym->name == cut_name) { cut = &fn; break; }
    if (cut == nullptr) {
        error = "function '" + cut_name + "' is not defined in " + base_name(unit_path);
        return false;
    }

    // The frozen pipeline: plan the tests, then build the canonical model from the plan.
    strategy::StrategyEngine eng(sema, prog);
    strategy::StrategyStats st{};
    strategy::TestPlan plan = eng.analyze(*cut, st);

    testmodel::TestProjectBuilder builder(sema, prog, &prof);
    out.project = builder.build(*cut, plan, cut_source);
    out.requirements = (unsigned)plan.requirements.size();
    out.unstubbable_externals = out.project.unstubbable_externals;

    // The C harness is a RENDERING of the model - the model stays the source of truth.
    generation::HarnessGenerator hg(sema, prog, &prof);
    out.compat_header  = hg.generate_compat_header();
    out.runtime_header = hg.generate_runtime_header();
    out.include_dirs   = include_dirs;   // needed to COMPILE the harness, not just to analyse

    // COVERAGE: instrument the CUT so the probes exist to fire when the harness runs.
    //
    // M13 could instrument, execute and summarise for a long time, and none of it was reachable:
    // generation embedded the plain CUT source, so no probe was ever placed and the product had no
    // coverage number at all. The instrumented text REPLACES the embedded source; the model is
    // untouched, because coverage is a property of how the CUT was built, not of the test cases.
    //
    // Off by default. Instrumented code is not the code that ships, and a user who did not ask to
    // measure coverage should get the harness they expected.
    if (want_coverage && cut->decl && cut->decl->body && cut->sym->decl &&
        sm.has(cut->sym->decl->span.file) && !out.project.cuts.empty()) {
        const core::FileId cut_file = cut->sym->decl->span.file;   // `f` is the source stream above
        const std::string_view span_text = sm.text_of(cut_file);

        // THE PROBE OFFSETS AND THE EMBEDDED TEXT MUST BE THE SAME BUFFER.
        //
        // Instrumentation splices probes at byte offsets taken from the AST. Those offsets are only
        // meaningful for the exact buffer the spans were recorded against; applied to any other
        // text they land wherever the byte count happens to reach. On queue.c that produced probes
        // spliced into the middle of comments and struct fields -
        //
        //     int8_t * pcHead;  cdi_cov_mark(18);  /**< ... storage arcdi_cov_mark(40); ea. */
        //
        // which is not valid C, so the harness failed to build. The failure surfaced as an opaque
        // "cl.exe compilation failed" and I initially mis-attributed it to the stub system.
        //
        // Small single-function fixtures happened to agree, which is why this passed its own tests.
        // Verified explicitly rather than assumed, and coverage is DECLINED rather than corrupting
        // the CUT: no coverage is a limitation, a harness that cannot compile is a broken tool.
        if (out.project.cuts[0].source != span_text) {
            out.coverage_instrumented = false;   // reported as unavailable, never silently wrong
        } else {
            cdi::coverage::Instrumentor inst;
            std::string instrumented =
                inst.instrument(span_text, cut->decl->body, sm, cut_file, out.coverage_plan);
            if (!instrumented.empty()) {
                out.project.cuts[0].source   = std::move(instrumented);
                out.project.coverage_enabled = true;
                out.runtime_header          += cdi::coverage::generate_coverage_runtime();
                out.coverage_instrumented    = true;
            }
        }
    }

    out.harness = testmodel::render_suite(out.project, out.compat_header, out.runtime_header);
    return true;
}

namespace {

// Register the same three backends the engine already describes through Facade::backends() and
// pick one. Shared ownership because the manager hands back a stable pointer, so `mgr` must
// outlive the result. Shared by run_tests and record_golden - they select identically.
testmodel::IExecutionBackend* pick_backend(execution::BackendManager& mgr,
                                           const std::string& backend_id,
                                           const std::vector<std::string>& include_dirs,
                                           std::string& error,
                                           const std::string& compiler_path = std::string{},
                                           const std::vector<std::string>& defines = {},
                                           const std::vector<std::string>& flags = {}) {
    // The declared toolchain travels to each compiler as ordinary flags - the mechanism
    // BackendConfig::extra_flags already exists for. Spelled per-toolchain here because the spelling
    // (/I vs -I, /D vs -D) IS the compiler-specific part; nothing above this line knows it.
    std::vector<std::string> msvc_flags, gcc_flags;
    for (const std::string& d : include_dirs) {
        msvc_flags.push_back("/I\"" + d + "\"");
        gcc_flags.push_back("-I\"" + d + "\"");
    }
    for (const std::string& d : defines) {          // preprocessor defines the user declared
        msvc_flags.push_back("/D" + d);
        gcc_flags.push_back("-D" + d);
    }
    for (const std::string& f : flags) {            // extra build flags, verbatim to both
        msvc_flags.push_back(f);
        gcc_flags.push_back(f);
    }

    execution::BackendConfig gcc_cfg;
    gcc_cfg.extra_flags   = gcc_flags;
    gcc_cfg.compiler_path = compiler_path;          // empty -> the backend discovers on PATH

    mgr.register_backend(std::make_shared<testmodel::HostMsvcBackend>(
        std::string{}, std::string{}, msvc_flags));
    mgr.register_backend(std::make_shared<execution::GccBackend>(gcc_cfg));
    mgr.register_backend(std::make_shared<execution::TaskingBackend>());

    if (backend_id.empty()) {
        // By CAPABILITY, never by name: the engine asks for something that can execute and takes
        // whatever is installed. This is the same selection the M17 platform contract defines.
        testmodel::BackendCapabilities need;
        need.execute = true;
        testmodel::IExecutionBackend* picked = mgr.select(need);
        if (picked == nullptr) error = "no available backend can execute (install a host toolchain)";
        return picked;
    }

    testmodel::IExecutionBackend* named = mgr.get(backend_id);
    if (named == nullptr) {
        error = "unknown backend '" + backend_id + "'";
        return nullptr;
    }
    // An explicitly named backend that cannot run is an error, not a silent fallback: the caller
    // asked a specific question and deserves the real answer.
    if (!named->available()) {
        error = "backend '" + backend_id + "' is not available on this machine";
        return nullptr;
    }
    if (!named->capabilities().execute) {
        error = "backend '" + backend_id + "' cannot execute (build-only)";
        return nullptr;
    }
    return named;
}

}  // namespace

bool set_expected_return(GeneratedTests& tests, const std::string& test_name,
                         long long expected, std::string& error) {
    for (testmodel::TestCase& tc : tests.project.cases) {
        if (tc.name != test_name) continue;
        // OracleEngine owns the transition (kind -> User, origin -> Edited, uid minted) so there is
        // ONE place that decides what an accepted edit means.
        testmodel::OracleEngine::set_user_return(tc, expected);
        return true;
    }
    error = "no generated test named '" + test_name + "'";
    return false;
}

bool run_tests(GeneratedTests& tests, const std::string& backend_id,
               RunSummary& out, std::string& error) {
    out = RunSummary{};

    if (tests.project.cases.empty()) {
        error = "no generated tests to run";
        return false;
    }

    execution::BackendManager mgr;
    // The configured backend is the DEFAULT; an explicitly named one (e.g. CLI --backend) still
    // wins. The compiler path, defines and flags the user declared are forwarded so the harness is
    // built exactly as configured - the whole point of a declared toolchain.
    const std::string effective_backend = backend_id.empty() ? tests.backend_id : backend_id;
    testmodel::IExecutionBackend* backend = pick_backend(
        mgr, effective_backend, tests.include_dirs, error,
        tests.compiler_path, tests.defines, tests.compiler_flags);
    if (backend == nullptr) return false;

    out.backend_id = backend->id();

    // OracleEngine::verify does the whole job: render with the SAME headers the harness was
    // generated against, run, compare each case against its oracle, append an ExecutionRecord and
    // set last_result. Cases with no oracle still record whether they executed or crashed.
    testmodel::OracleEngine oracle(*backend, tests.compat_header, tests.runtime_header);
    testmodel::VerificationReport report = oracle.verify(tests.project, "cli-run");

    // COVERAGE: the probes wrote "CDI_COV <test> <id>" to stdout. Summarise them against the plan
    // that placed them - the plan is the denominator, the fired ids are the numerator. Without the
    // plan a fired-id list says nothing, which is why GeneratedTests retains it.
    if (tests.coverage_instrumented && !report.stdout_text.empty()) {
        const cdi::coverage::CoverageResult cov = cdi::coverage::parse_coverage(report.stdout_text);
        const cdi::coverage::CoverageSummary sum =
            cdi::coverage::summarize(tests.coverage_plan, cov.aggregate);

        out.coverage_available       = true;
        out.cov_statements           = (unsigned)sum.statements;
        out.cov_statements_hit       = (unsigned)sum.statements_hit;
        out.cov_decisions            = (unsigned)sum.decisions;
        out.cov_decisions_hit        = (unsigned)sum.decisions_hit;
        out.cov_branches             = (unsigned)sum.branches;
        out.cov_branches_hit         = (unsigned)sum.branches_hit;
        out.cov_conditions           = (unsigned)sum.conditions;
        out.cov_conditions_hit       = (unsigned)sum.conditions_hit;

        // Per-test attribution, written back onto the cases so it persists with the model rather
        // than living only for this call.
        for (auto& tc : tests.project.cases) {
            auto it = cov.per_test.find(tc.name);
            if (it != cov.per_test.end()) tc.coverage.covered_blocks = it->second;
        }
    }

    out.ran         = report.ran;
    out.total       = (unsigned)report.total;
    out.passed      = (unsigned)report.passed;
    out.failed      = (unsigned)report.failed;
    out.regressions = (unsigned)report.regressions;
    out.run_id      = report.run_id;

    // The backend's own diagnosis, when it gave one, beats a generic message: "timeout after 30s"
    // or "3 symbols still unresolved after recovery" tells a user what to do next; "did not run"
    // does not.
    if (!report.detail.empty())
        out.detail = "[" + report.status + "] " + report.detail;

    if (!report.ran) {
        if (out.detail.empty())
            out.detail = "harness did not run on backend '" + out.backend_id + "'";
        error = out.detail;
        return false;
    }
    return true;
}

bool record_golden(GeneratedTests& tests, const std::string& backend_id,
                   RunSummary& out, std::string& error) {
    out = RunSummary{};

    if (tests.project.cases.empty()) {
        error = "no generated tests to record a baseline for";
        return false;
    }

    execution::BackendManager mgr;
    // The configured backend is the DEFAULT; an explicitly named one (e.g. CLI --backend) still
    // wins. The compiler path, defines and flags the user declared are forwarded so the harness is
    // built exactly as configured - the whole point of a declared toolchain.
    const std::string effective_backend = backend_id.empty() ? tests.backend_id : backend_id;
    testmodel::IExecutionBackend* backend = pick_backend(
        mgr, effective_backend, tests.include_dirs, error,
        tests.compiler_path, tests.defines, tests.compiler_flags);
    if (backend == nullptr) return false;

    out.backend_id = backend->id();

    // OracleEngine::record_golden runs the project once with expectations empty (so the harness
    // records actuals and asserts nothing but smoke), then writes what it observed back into each
    // case as its expected values. Nothing here interprets those values - that is the point.
    testmodel::OracleEngine oracle(*backend, tests.compat_header, tests.runtime_header);
    if (!oracle.record_golden(tests.project)) {
        out.detail = "harness did not run on backend '" + out.backend_id + "'";
        error = out.detail;
        return false;
    }

    // Report how many cases actually carry a baseline now. A case whose output could not be
    // observed (void return, aggregate return, no written globals) stays without one, and saying
    // so is more useful than reporting the case count.
    out.ran   = true;
    out.total = (unsigned)tests.project.cases.size();
    for (const testmodel::TestCase& tc : tests.project.cases)
        if (tc.oracle.kind == testmodel::OracleSpec::Kind::Golden) ++out.passed;

    return true;
}

namespace {

// A test case's identity for baseline matching: its CUT plus the set of input assignments.
//
// NOT the name or id - both are positional (builder.cpp assigns `id = cases.size() + 1` and embeds
// that ordinal in the name), so inserting or removing one test would shift every later case and
// attach baselines to the wrong tests. The inputs are what an oracle is actually a function of.
//
// Sorted so that a change in the order inputs are emitted - which carries no meaning - does not
// change identity. The `target=value` form is the one Expansion already uses for dedup.
// WI-01: a second, private definition of identity used to live here - a workaround for positional
// ids that predates stable_key. It is GONE rather than delegated: keeping a same-named shim made
// every call ambiguous by ADL, and more importantly a second name for one concept is how the two
// drift apart again. Call sites now name testmodel::case_identity explicitly.

}  // namespace

bool import_golden(GeneratedTests& tests, const std::string& baseline_path,
                   RunSummary& out, std::string& error) {
    out = RunSummary{};

    std::ifstream f(baseline_path, std::ios::binary);
    if (!f) {
        error = "cannot open baseline '" + baseline_path + "'";
        return false;
    }
    std::string doc((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());

    testmodel::TestProject baseline;
    if (!testmodel::deserialize(doc, baseline, error)) return false;

    // Index the baseline by identity. Only cases that actually carry expectations are worth
    // importing; one without a baseline has nothing to say about the new code.
    // WI-01: match by the STABLE KEY when the baseline has one, and fall back to input identity for
    // documents written before schema v3. Both are indexed, so a v2 baseline keeps working exactly
    // as it did while a v3 one gains a key that survives inputs being edited.
    std::unordered_map<std::string, const testmodel::TestCase*> by_identity;
    for (const testmodel::TestCase& tc : baseline.cases) {
        if (tc.oracle.kind == testmodel::OracleSpec::Kind::None) continue;
        by_identity[testmodel::case_identity(tc)] = &tc;                       // v2 fallback
        if (!tc.identity().empty()) by_identity[tc.identity()] = &tc;   // v3 preferred
    }

    out.total = (unsigned)tests.project.cases.size();

    for (testmodel::TestCase& tc : tests.project.cases) {
        // Prefer the regenerated case's own identity; fall back to input matching. A `uid` set by a
        // manual edit therefore reattaches its baseline even when the engine has since changed the
        // inputs - which is the whole reason a content key alone is not sufficient.
        auto it = by_identity.end();
        if (!tc.identity().empty()) it = by_identity.find(tc.identity());
        if (it == by_identity.end()) it = by_identity.find(testmodel::case_identity(tc));
        if (it == by_identity.end()) continue;   // no baseline for these inputs - leave it alone
        const testmodel::TestCase& src = *it->second;

        // ORACLE DATA ONLY. Source, inputs, name, id, category and history stay as regenerated -
        // importing any of those would re-import the OLD code's behaviour and defeat the check.
        tc.oracle.has_expected_return = src.oracle.has_expected_return;
        tc.oracle.expected_return     = src.oracle.expected_return;
        tc.oracle.expected_globals    = src.oracle.expected_globals;
        tc.oracle.kind                = src.oracle.kind;

        // Stub call-count expectations travel with the oracle, matched by stub name (stub names
        // are real symbols, not generated labels, so they ARE stable).
        for (const testmodel::StubConfig& sb : src.stubs)
            for (testmodel::StubConfig& dst : tc.stubs)
                if (dst.name == sb.name) {
                    dst.expect_called        = sb.expect_called;
                    dst.expected_call_count  = sb.expected_call_count;
                }

        ++out.passed;
    }

    out.ran = true;
    return true;
}

}  // namespace cdi::engine
