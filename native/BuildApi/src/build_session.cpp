// buildapi/src/build_session.cpp - the Build/Run API implementation (M1, Stage 3 Wave 1).
//
// Composes the completed Build Orchestrator (Stage 2) behind the opaque BuildSession. The Engine and the
// orchestrator are UNCHANGED: this layer only orchestrates build_environment (S2.6) + run_selection (S2.5),
// weaving in cancellation (checked between the build and each test - the frozen aggregator has no hooks)
// and progress, and maps engine results (ExecStatus / BuildFailure) to Product-safe text.

#include "buildapi/build_session.h"

#include "test_suite_internal.h"

#include "buildorchestrator/build_cache.h"
#include "buildorchestrator/build_facade.h"       // build_environment
#include "buildorchestrator/compiler_profile.h"   // resolve_profile / ResolvedToolchain
#include "buildorchestrator/dispatch.h"           // run_selection / Selection
#include "buildorchestrator/gcc_compiler.h"
#include "buildorchestrator/msvc_compiler.h"

#include "buildorchestrator/signature_builder.h"  // compute_build_signature (history summary)

#include "history/history_records.h"

#include "execution/execution_config.h"
#include "profile/tasking_profile.h"
#include "testmodel/execution_backend.h"          // to_string(ExecStatus)

#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace cdi::api {

// ------------------------------------------------------------------ session state (hidden)
struct BuildSession::Impl {
    cdi::build::ResolvedToolchain               toolchain;
    cdi::profile::TASKINGProfile                profile;    // frontend profile (source dialect)
    cdi::build::BuildCache                       cache;      // session-scoped
    std::string                                  work_root;
    std::unique_ptr<cdi::build::IHarnessCompiler> compiler;
    cdi::history::HistoryStore                   history;    // derived; never influences execution
    std::string                                  history_path;   // empty => in-memory only
    int                                          counter = 0;    // monotonic session id (deterministic)
};

BuildSession::BuildSession() : impl_(std::make_unique<Impl>()) {}
BuildSession::~BuildSession() = default;
BuildSession::BuildSession(BuildSession&&) noexcept = default;
BuildSession& BuildSession::operator=(BuildSession&&) noexcept = default;

core::Result<BuildSession> BuildSession::open(std::string_view toolchain_profile, std::string_view work_root,
                                              std::string_view history_path) {
    core::Result<cdi::build::ResolvedToolchain> rt = cdi::build::resolve_profile(toolchain_profile);
    if (!rt) return rt.error();

    BuildSession s;
    s.impl_->toolchain = rt.value();
    s.impl_->work_root = std::string(work_root);
    const std::string p(toolchain_profile);
    if (p.find("gcc") != std::string::npos)
        s.impl_->compiler = std::make_unique<cdi::build::GccHarnessCompiler>();
    else
        s.impl_->compiler = std::make_unique<cdi::build::MsvcHarnessCompiler>();
    if (!history_path.empty()) {
        s.impl_->history_path = std::string(history_path);
        s.impl_->history = cdi::history::HistoryStore::load(s.impl_->history_path);
    }
    return s;
}

const cdi::history::HistoryStore& BuildSession::history() const noexcept { return impl_->history; }

// ------------------------------------------------------------------ helpers (file-local)
namespace {

cdi::execution::BackendConfig backend_config(const cdi::build::ResolvedToolchain& tc,
                                             const cdi::product::TestEnvironment& env) {
    cdi::execution::BackendConfig cfg;
    cfg.compiler_path = tc.compiler_path;
    cfg.vcvars_path   = tc.vcvars_path;
    cfg.extra_flags   = env.compiler.flags;
    return cfg;
}

void fire(const ProgressCallback& cb, ProgressEvent ev) { if (cb) cb(ev); }

std::string to_hex(std::uint64_t v) {
    static const char* kHex = "0123456789abcdef";
    std::string s(16, '0');
    for (int i = 15; i >= 0; --i) { s[static_cast<std::size_t>(i)] = kHex[v & 0xF]; v >>= 4; }
    return s;
}

}  // namespace

// The one composition path; `do_run`/`ids` select build-only, run-all, or run-subset. Takes the session's
// fields individually (not the private Impl) so this free function needs no access to BuildSession's
// internals.
static SessionReport run_impl(cdi::build::ResolvedToolchain& toolchain,
                              const cdi::profile::CompilerProfile& profile,
                              cdi::build::BuildCache& cache, const std::string& work_root,
                              cdi::build::IHarnessCompiler& compiler,
                              const product::TestEnvironment& env, const TestSuite& suite, bool do_run,
                              const std::vector<TestId>* ids,
                              const core::CancellationToken& cancel, const ProgressCallback& progress) {
    SessionReport report;

    fire(progress, ProgressEvent{ProgressEvent::Phase::BuildStarted, "", "", "", 0, 0, "", "building environment"});

    const auto& projects = suite.impl()->projects;
    cdi::build::EnvironmentBuildResult built = cdi::build::build_environment(
        env, projects, profile, toolchain, compiler, cache, work_root);

    report.diagnostics = built.diagnostics;

    if (built.build_status) {
        report.built = false;
        report.failure_stage   = built.build_status->stage_name();
        report.failure_message = built.build_status->message;
        report.failure_log     = built.build_status->log;
        fire(progress, ProgressEvent{ProgressEvent::Phase::BuildFailed, "", "", "", 0, 0, "", report.failure_message});
        return report;
    }
    report.built = true;
    fire(progress, ProgressEvent{ProgressEvent::Phase::BuildCompleted, "", "", "", 0, 0, "", "build complete"});
    if (!do_run) return report;

    // Resolve the run targets (identity -> owning artifact) WITHOUT exposing indices above this layer.
    struct Target { const cdi::build::BuildArtifact* art; cdi::build::TestIdentity id; };
    std::vector<Target> targets;
    if (ids == nullptr) {                                   // run all
        for (const auto& h : built.artifacts)
            for (const auto& id : h.get().dispatch_map.ordered)
                targets.push_back(Target{&h.get(), id});
    } else {                                                // run subset (each identity -> its owning UUT)
        for (const TestId& tid : *ids) {
            cdi::build::TestIdentity id{tid.source_unit, tid.function, tid.name};
            const cdi::build::BuildArtifact* owner = nullptr;
            for (const auto& h : built.artifacts)
                if (h.get().dispatch_map.index_of(id).has_value()) { owner = &h.get(); break; }
            targets.push_back(Target{owner, id});
        }
    }

    const int total = static_cast<int>(targets.size());
    fire(progress, ProgressEvent{ProgressEvent::Phase::ExecutionStarted, "", "", "", 0, total, "", "running tests"});

    const cdi::execution::BackendConfig cfg = backend_config(toolchain, env);
    int index = 0;
    for (const Target& t : targets) {
        if (cancel.is_cancelled()) { report.cancelled = true; break; }   // cooperative, between tests
        ++index;
        fire(progress, ProgressEvent{ProgressEvent::Phase::TestStarted, t.id.source_unit, t.id.cut, t.id.name,
                                     index, total, "", ""});

        TestResult tr;
        tr.source_unit = t.id.source_unit; tr.function = t.id.cut; tr.name = t.id.name;
        if (t.art == nullptr) {                              // identity in no built UUT
            tr.status = "invalid-configuration";
            tr.detail = "identity not found in any built UUT";
        } else {
            std::vector<cdi::build::TestOutcome> outs =
                cdi::build::run_selection(*t.art, cdi::build::Selection::one(t.id), cfg);
            const cdi::build::TestOutcome& o = outs.front();
            tr.status      = cdi::testmodel::to_string(o.status);   // ExecStatus vocabulary as text
            tr.passed      = o.passed;
            tr.duration_ms = o.duration_ms;
            tr.detail      = o.log;
        }
        fire(progress, ProgressEvent{ProgressEvent::Phase::TestFinished, tr.source_unit, tr.function, tr.name,
                                     index, total, tr.status, ""});
        report.results.push_back(std::move(tr));
    }

    fire(progress, ProgressEvent{ProgressEvent::Phase::ExecutionCompleted, "", "", "", index, total, "", "done"});
    return report;
}

SessionReport BuildSession::build(const product::TestEnvironment& env, const TestSuite& suite,
                                  const core::CancellationToken& cancel, const ProgressCallback& progress) {
    const std::size_t before = impl_->cache.size();
    SessionReport rep = run_impl(impl_->toolchain, impl_->profile, impl_->cache, impl_->work_root,
                                 *impl_->compiler, env, suite, /*do_run=*/false, /*ids=*/nullptr, cancel, progress);
    record_session(rep, env, /*build_reused=*/rep.built && impl_->cache.size() == before);
    return rep;
}

SessionReport BuildSession::run(const product::TestEnvironment& env, const TestSuite& suite,
                                const core::CancellationToken& cancel, const ProgressCallback& progress) {
    const std::size_t before = impl_->cache.size();
    SessionReport rep = run_impl(impl_->toolchain, impl_->profile, impl_->cache, impl_->work_root,
                                 *impl_->compiler, env, suite, /*do_run=*/true, /*ids=*/nullptr, cancel, progress);
    record_session(rep, env, /*build_reused=*/rep.built && impl_->cache.size() == before);
    return rep;
}

SessionReport BuildSession::run_selection(const product::TestEnvironment& env, const TestSuite& suite,
                                          const std::vector<TestId>& ids,
                                          const core::CancellationToken& cancel, const ProgressCallback& progress) {
    const std::size_t before = impl_->cache.size();
    SessionReport rep = run_impl(impl_->toolchain, impl_->profile, impl_->cache, impl_->work_root,
                                 *impl_->compiler, env, suite, /*do_run=*/true, &ids, cancel, progress);
    record_session(rep, env, /*build_reused=*/rep.built && impl_->cache.size() == before);
    return rep;
}

// Map a completed operation's Product-safe report into an append-only history SessionRecord. History is
// derived: this reads `report` and writes a record; it never alters execution or `report`.
void BuildSession::record_session(const SessionReport& report, const product::TestEnvironment& env,
                                  bool build_reused) {
    cdi::history::SessionRecord rec;
    rec.session_id = "s" + std::to_string(++impl_->counter);   // deterministic, monotonic (no wall clock)
    rec.timestamp  = rec.session_id;
    rec.toolchain  = impl_->toolchain.profile;
    rec.environment = env.name;
    rec.build_signature = to_hex(cdi::build::compute_build_signature(env, impl_->toolchain).code_hash);
    rec.built = report.built;
    rec.cancelled = report.cancelled;
    rec.build_reused = build_reused;
    rec.build_status = report.built ? "built" : report.failure_stage;

    long long total_ms = 0;
    bool all_passed = true;
    for (const TestResult& r : report.results) {
        cdi::history::RunRecord rr;
        rr.run_id = rec.session_id;
        rr.source_unit = r.source_unit; rr.function = r.function; rr.name = r.name;
        rr.status = r.status; rr.passed = r.passed; rr.duration_ms = r.duration_ms;
        rr.failure_reason = r.passed ? std::string{} : r.detail;
        rr.build_reused = build_reused;
        rr.timestamp = rec.session_id;
        rec.runs.push_back(std::move(rr));
        total_ms += r.duration_ms;
        if (!r.passed) all_passed = false;
    }
    rec.duration_ms = total_ms;
    rec.overall_result = !report.built ? "build-failed"
                       : report.cancelled ? "cancelled"
                       : report.results.empty() ? "built"
                       : all_passed ? "passed" : "failed";

    impl_->history.append(std::move(rec));
    if (!impl_->history_path.empty()) (void)impl_->history.save(impl_->history_path);   // atomic; best-effort
}

}  // namespace cdi::api
