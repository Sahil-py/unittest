// environment/constructor_index.h - EM2a: the Constructor Knowledge Layer.
//
// A read-only, domain-agnostic store of the DERIVED knowledge ADR-020 identified as missing: for an
// object type, which functions construct / initialise / reset / destroy / operate on it, which
// object family it belongs to, and its lifecycle. This is knowledge ABOUT the program, kept
// SEPARATE from Analysis (no parser/analysis change) and reusable by Environment Modeling,
// Generation, UI, Oracle, and future assistance.
//
// EM2a SCOPE: representation + lookup ONLY. No inference (the index is populated by explicit
// register() calls, e.g. a curated domain provider), and NO fixture generation.
//
// DEPENDENCIES  Standard library only.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace cdi::environment {

// The role a function plays with respect to an object type.
enum class ApiRole : std::uint8_t {
    Unknown,
    Constructor,    // produces a new object (returns it or fills a T* out-param)
    Destructor,     // releases an object
    Initializer,    // initialises caller-owned storage in place (e.g. vListInitialise)
    Reset,          // returns an existing object to a known state
    Operation,      // operates on an existing object (the typical unit-under-test)
    Configuration   // sets an object's state for a scenario (e.g. pre-load a queue)
};

// The domain family an object type belongs to. Deliberately generic - domain providers map their
// types onto these; Unknown covers anything unrecognised or non-domain.
enum class ObjectFamily : std::uint8_t {
    Unknown, Queue, Task, Timer, Semaphore, List, StreamBuffer, EventGroup
};

[[nodiscard]] const char* to_string(ApiRole) noexcept;
[[nodiscard]] const char* to_string(ObjectFamily) noexcept;

// The lifecycle-management knowledge for one object type. Fields are function names (empty when a
// role has no API - e.g. List has an initializer but no constructor/destructor). `operations` and
// `configurations` enumerate the remaining roles for completeness.
struct ConstructorInfo {
    std::string              object_type;   // e.g. "QueueHandle_t"
    ObjectFamily             family = ObjectFamily::Unknown;
    std::string              constructor;   // e.g. "xQueueCreate"
    std::string              initializer;   // e.g. "prvInitialiseNewQueue" / "vListInitialise"
    std::string              reset;         // e.g. "xQueueGenericReset"
    std::string              destructor;    // e.g. "vQueueDelete"
    std::vector<std::string> operations;    // e.g. "xQueueReceive", "xQueueSend"
    std::vector<std::string> configurations;// e.g. "xQueueSend" (to pre-load)

    [[nodiscard]] bool has_constructor() const noexcept { return !constructor.empty(); }
    [[nodiscard]] bool has_destructor()  const noexcept { return !destructor.empty(); }
    [[nodiscard]] bool has_initializer() const noexcept { return !initializer.empty(); }
};

// One ordered lifecycle stage. `function` may be empty for the Operation stage (that is the CUT).
struct LifecycleStage {
    ApiRole     role = ApiRole::Unknown;
    std::string function;
};

// The ordered lifecycle for an object type: construct/initialise -> operate -> destroy. Metadata
// only; describes the ORDER APIs are used, executes nothing.
struct Lifecycle {
    std::string                 object_type;
    ObjectFamily                family = ObjectFamily::Unknown;
    std::vector<LifecycleStage> stages;
    [[nodiscard]] bool empty() const noexcept { return stages.empty(); }
};

// The read-only index. Populated by register_type(); queried by object type or by any of the
// role-bearing function names. No inference and no I/O.
class ConstructorIndex {
public:
    void register_type(ConstructorInfo info);          // register()

    [[nodiscard]] const ConstructorInfo* by_object_type(std::string_view type) const;
    [[nodiscard]] const ConstructorInfo* by_constructor(std::string_view fn) const;
    [[nodiscard]] const ConstructorInfo* by_destructor(std::string_view fn) const;
    [[nodiscard]] const ConstructorInfo* by_initializer(std::string_view fn) const;
    [[nodiscard]] const ConstructorInfo* by_reset(std::string_view fn) const;

    // The role a registered function plays (Constructor/Destructor/Initializer/Reset/Operation/
    // Configuration); Unknown if the function is not registered against any type.
    [[nodiscard]] ApiRole role_of(std::string_view fn) const;

    // The ordered lifecycle for a type (empty if the type is unknown).
    [[nodiscard]] Lifecycle lifecycle(std::string_view type) const;

    [[nodiscard]] std::vector<std::string> object_types() const;
    [[nodiscard]] std::size_t size() const noexcept { return infos_.size(); }
    [[nodiscard]] bool        empty() const noexcept { return infos_.empty(); }

private:
    std::vector<ConstructorInfo> infos_;
};

}  // namespace cdi::environment
