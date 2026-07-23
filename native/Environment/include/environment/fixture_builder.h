// environment/fixture_builder.h - FB1: turn an EnvironmentModel into a GeneratedFixture that the
// harness generator can emit as construct-before / destroy-after code.
//
// FB1 is the first step that lets the Environment subsystem influence generated code. It CONSUMES
// the already-populated EnvironmentModel (objects + setup/teardown from the ConstructorResolver) and
// emits, per object, the declaration / construction expression / teardown call bound to the CUT
// parameter. It performs NO inference: only objects the model already carries are built.
//
// Non-derivable CONSTRUCTOR ARGUMENTS (queue length/item-size, list storage, ...) are supplied by a
// small, explicit per-family template - the "argument semantics" ADR-024 identified as non-derivable.
// A family without a template is reported as skipped (never guessed - see build()).
//
// The representation stays language-neutral (structured strings); the C specifics live only in the
// template table.
//
// DEPENDENCIES  Environment (EnvironmentModel, constructor_index for ObjectFamily) + std library.

#pragma once

#include "environment/constructor_index.h"
#include "environment/environment_model.h"

#include <string>
#include <vector>

namespace cdi::environment {

// One CUT parameter bound to a constructed object.
struct FixtureBinding {
    std::string  param_symbol;   // the CUT parameter this fixture supplies (e.g. "xQueue")
    ObjectFamily family = ObjectFamily::Unknown;
    std::string  extra_decl;     // extra local storage, e.g. "List_t cdi_fx_pxList;"  (may be empty)
    std::string  setup_stmt;     // statement run before binding, e.g. "vListInitialise(&cdi_fx_pxList);"
    std::string  bind_expr;      // rvalue for the parameter local, e.g. "xQueueGenericCreate(4, sizeof(long), 0)"
    std::string  teardown_call;  // destructor function name, called with the param local (may be empty)
};

// The generated fixture for one CUT.
struct GeneratedFixture {
    std::vector<FixtureBinding> bindings;   // one per successfully-built object
    std::vector<std::string>    skipped;    // "<param>: <reason>" for objects we would not guess
    // A heap-allocating constructor (xQueueCreate, ...) needs a real allocator, but the isolated
    // harness stubs pvPortMalloc. When any bound object allocates, the fixture supplies a real,
    // malloc-backed heap (`runtime`) and names the functions it provides (`provided`) so their stubs
    // are suppressed. Empty for caller-owned objects (List) that allocate nothing.
    std::string                 runtime;    // C definitions to emit once in the harness
    std::vector<std::string>    provided;   // function names the fixture defines (skip their stubs)
    [[nodiscard]] bool empty() const noexcept { return bindings.empty(); }
};

class FixtureBuilder {
public:
    // Build a fixture from an EnvironmentModel. Deterministic: identical models -> identical output.
    // Objects whose family has no construction template are reported in `skipped` and produce no
    // code (Task 5: do not guess, emit nothing, report why).
    [[nodiscard]] static GeneratedFixture build(const EnvironmentModel& model);

    // The object families FB1 can construct.
    [[nodiscard]] static bool supported(ObjectFamily family) noexcept;
};

}  // namespace cdi::environment
