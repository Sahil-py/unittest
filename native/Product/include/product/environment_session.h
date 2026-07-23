// product/environment_session.h - TestEnvironment lifecycle (P0 Stage 4).
//
// WHAT THIS IS
//   The manager of a TestEnvironment's lifetime: create / load / save / save-as / reload / clone /
//   delete, plus dirty tracking and the binding to a file path. It COORDINATES existing components
//   (the domain model + the Stage 3 serializer + the filesystem + core::Result/Status) - it does not
//   replace any of them and duplicates no serialization or parsing logic.
//
// WHERE STATE LIVES (deliberate, per the architecture)
//   - Dirty state lives HERE, not in the model and not in the serializer. It is computed by
//     comparing the working model against the last-persisted snapshot (the model already has value
//     equality), so no mutation interception is needed.
//   - Filesystem behaviour lives HERE. The serializer never touches files.
//   - Identity minting lives HERE (a create-time / lifecycle concern the domain model deferred).
//
// NOT IN THIS STAGE  validation (Stage 5). save() does not validate.
//
// DEPENDENCIES  Core (Result/Status) + the domain model + the Stage 3 store. Product depends on Core.

#pragma once

#include "product/test_environment.h"

#include "core/expected.h"   // core::Result / core::Status
#include "core/json.h"       // core::json::Value - opaque carrier for preserved unknown keys

#include <string>

namespace cdi::product {

// The lifecycle state of a session (P0 Lifecycle Spec 1).
enum class EnvironmentState {
    New,     // never persisted (no bound path)
    Clean,   // bound to a file and equal to what is on disk
    Dirty,   // bound to a file but changed since it was last saved/loaded
};

// One open, in-memory TestEnvironment being managed. A value type; copy/move are the defaults.
//
// WHY A CLASS (not free functions): dirty tracking requires state that persists ACROSS operations -
// the working model, the last-persisted snapshot, and the bound path. That state must live somewhere
// that is neither the persistence layer nor the domain model, so a small session object owns it.
class EnvironmentSession {
public:
    // --- Lifecycle entry points ---

    // Create a brand-new, unsaved environment with a freshly minted stable id. Cannot fail.
    [[nodiscard]] static EnvironmentSession create(std::string name);

    // Load an environment from a file. Reuses the Stage 3 deserializer. Errors: NotFound / IoError
    // (filesystem) or MalformedInput / Unsupported (document). All-or-nothing: no session on error.
    [[nodiscard]] static core::Result<EnvironmentSession> load(std::string path);

    // Delete an environment file (and its backup). Idempotent; IoError on a real failure.
    [[nodiscard]] static core::Status remove(const std::string& path);

    // --- Persistence of THIS session (atomic; reuses the Stage 3 serializer) ---

    // Save to the bound path. A NEW session (no bound path) returns InvalidState - use save_as.
    [[nodiscard]] core::Status save();

    // Serialize to `path`, then bind this session to it. Handles a NEW session's first save.
    [[nodiscard]] core::Status save_as(std::string path);

    // Re-read the bound path, discarding unsaved edits. All-or-nothing: on error the current model is
    // preserved. (The caller is responsible for confirming when dirty - that is a UI concern.)
    [[nodiscard]] core::Status reload();

    // --- Derivation ---

    // A deep, independent copy with a NEW minted id and the given name; this session is untouched.
    [[nodiscard]] EnvironmentSession clone(std::string new_name) const;

    // --- Access + state ---

    [[nodiscard]] const TestEnvironment& environment() const noexcept { return env_; }
    TestEnvironment& environment() noexcept { return env_; }   // mutable; edits reflected in state()

    [[nodiscard]] const std::string& path() const noexcept { return path_; }
    [[nodiscard]] EnvironmentState state() const;
    [[nodiscard]] bool is_new() const noexcept { return path_.empty(); }
    [[nodiscard]] bool is_dirty() const { return state() != EnvironmentState::Clean; }

private:
    EnvironmentSession() = default;

    TestEnvironment env_;     // the working model
    TestEnvironment saved_;   // last-persisted snapshot (meaningful only once bound to a path)
    std::string     path_;    // bound file path; empty => NEW (never saved)

    // Unknown top-level keys read from (or destined for) the file, preserved verbatim across
    // load/save/reload/clone so forward-compatible fields are never dropped. Opaque passthrough:
    // it is NOT user-editable intent, so it does not participate in dirty tracking, and it is NOT
    // part of the domain model (which stays persistence-agnostic).
    core::json::Value preserved_extras_;
};

}  // namespace cdi::product
