// buildorchestrator/build_cache.h - the build cache (P3 Stage 2, S2.4).
//
// A deterministic cache around the proven S2.3 build pipeline. Keyed ONLY on the BuildSignature (the
// code axis) - never timestamps, filesystem metadata, pointer identity, or unordered iteration. A HIT
// reuses the existing BuildArtifact and NEVER invokes the compiler again; a MISS calls the supplied build
// thunk once and stores the result. Immutable artifacts are shared (shared_ptr<const>), never duplicated.
//
// SCOPE (S2.4): lookup + insert ONLY. NO eviction, NO LRU, NO persistence, NO cleanup (future work).
//
// DEPENDENCIES  S2.0 build DTOs + harness_build.h (BuildOutcome) + core/expected.h + std.

#pragma once

#include "buildorchestrator/build_artifact.h"
#include "buildorchestrator/build_artifact_handle.h"
#include "buildorchestrator/build_failure.h"
#include "buildorchestrator/build_signature.h"
#include "buildorchestrator/harness_build.h"   // cdi::build::BuildOutcome

#include "core/expected.h"

#include <cstddef>
#include <memory>
#include <unordered_map>
#include <utility>

namespace cdi::build {

// get_or_build's result: a handle to the (cached or freshly built) artifact, or the build's BuildFailure.
using CacheResult = core::Expected<BuildArtifactHandle, BuildFailure>;

// A content-addressed build cache. The key is the BuildSignature (BuildSignature::Hash + operator==).
class BuildCache {
public:
    // Return a handle to the artifact for `sig`. On a HIT the compiler is NOT invoked. On a MISS the
    // `build_fn` thunk (which must return a BuildOutcome) is called exactly once; a successful build is
    // stored (shared, immutable) and a FAILURE is NOT cached (so a fixed environment can retry).
    template <typename BuildFn>
    [[nodiscard]] CacheResult get_or_build(const BuildSignature& sig, BuildFn&& build_fn) {
        if (auto it = entries_.find(sig); it != entries_.end())
            return BuildArtifactHandle{it->second};              // HIT - no compile, artifact reused

        BuildOutcome outcome = std::forward<BuildFn>(build_fn)();  // MISS - build exactly once
        if (!outcome) return outcome.error();                     // failures are NOT cached

        auto ptr = std::make_shared<const BuildArtifact>(std::move(outcome).value());
        entries_.emplace(sig, ptr);
        return BuildArtifactHandle{ptr};
    }

    [[nodiscard]] bool contains(const BuildSignature& sig) const { return entries_.find(sig) != entries_.end(); }
    [[nodiscard]] std::size_t size() const noexcept { return entries_.size(); }

private:
    std::unordered_map<BuildSignature, std::shared_ptr<const BuildArtifact>, BuildSignature::Hash> entries_;
};

}  // namespace cdi::build
