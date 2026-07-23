// environment/constructor_resolver.h - EM2b: resolve the runtime objects a CUT needs, using the
// Constructor Knowledge Layer (EM2a). READ-ONLY and REPORT-ONLY: it produces structured resolutions
// and can populate an in-memory EnvironmentModel, but generates NO fixtures/harness code.
//
// DECOUPLING: the resolver takes (symbol, declared-type) string bindings, not Analysis types, so the
// Environment module stays a leaf. A thin driver extracts a CUT's parameter/global types from the
// frozen Analysis model and feeds them here (no Analysis change).
//
// DEPENDENCIES  Environment (ConstructorIndex, EnvironmentModel) + standard library.

#pragma once

#include "environment/constructor_index.h"
#include "environment/environment_model.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cdi::environment {

// Confidence of a single object resolution. Never a guess.
enum class ResolutionStatus : std::uint8_t {
    Resolved,            // exactly one known constructor for the type
    MultipleCandidates,  // more than one plausible constructor - ambiguous, do not pick
    Unknown,             // an object that needs construction, but no constructor is known
    Unsupported          // examined, but not a constructor-buildable object (data buffer / callback)
};
[[nodiscard]] const char* to_string(ResolutionStatus) noexcept;

// One resolved (or unresolved) object required by a CUT.
struct ResolvedObject {
    std::string      binding;        // "parameter" | "global"
    std::string      symbol_name;    // the param/global identifier
    std::string      declared_type;  // as given (e.g. "const QueueHandle_t")
    std::string      base_type;      // normalised (e.g. "QueueHandle_t")
    ObjectFamily     family = ObjectFamily::Unknown;
    std::string      constructor, initializer, destructor;
    Lifecycle        lifecycle;
    ResolutionStatus status = ResolutionStatus::Unknown;
    std::string      note;           // why (human-readable)
};

// The resolution of one CUT: the construction-requiring bindings only (scalars are not objects).
struct CutResolution {
    std::string cut_name;
    std::vector<ResolvedObject> objects;
    int resolved = 0, ambiguous = 0, unknown = 0, unsupported = 0;

    // Every construction-requiring object has a known constructor (and there is at least one).
    [[nodiscard]] bool fully_resolved() const noexcept {
        return unknown == 0 && unsupported == 0 && ambiguous == 0 && resolved > 0;
    }
};

class ConstructorResolver {
public:
    explicit ConstructorResolver(const ConstructorIndex& index) : index_(index) {}

    using Binding = std::pair<std::string, std::string>;   // (symbol_name, declared_type)

    // Resolve a CUT's parameters (and, optionally, the globals it reads). Only bindings that require
    // runtime construction appear in the result; pure scalars are excluded.
    [[nodiscard]] CutResolution resolve(std::string_view cut_name,
                                        const std::vector<Binding>& params,
                                        const std::vector<Binding>& read_globals = {}) const;

    // Task 5: populate an EnvironmentModel from a resolution - ObjectInstances + Setup/Teardown
    // actions for each RESOLVED object. In-memory ONLY; no serialization, no generation. Ambiguous/
    // unknown/unsupported objects are skipped (never guessed).
    void populate(const CutResolution& res, EnvironmentModel& out) const;

    // Type helpers (public for testing).
    [[nodiscard]] static std::string  normalize_type(std::string_view declared, bool* is_pointer = nullptr);
    [[nodiscard]] static bool         is_scalar_type(std::string_view base) noexcept;

private:
    ResolvedObject resolve_one(const char* binding_kind, const Binding& b) const;

    const ConstructorIndex& index_;
};

}  // namespace cdi::environment
