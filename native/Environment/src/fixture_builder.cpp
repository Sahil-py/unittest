#include "environment/fixture_builder.h"

namespace cdi::environment {
namespace {

bool contains(const std::string& s, const char* sub) { return s.find(sub) != std::string::npos; }

// Classify an object type into a family FB1 knows how to construct. Deliberately narrow: only the
// families with a simple, valid construction template are recognised; everything else is Unknown and
// will be reported as skipped (never guessed).
ObjectFamily classify(const std::string& t) {
    // Static*_t is caller-PROVIDED storage for a *Static create variant, not a constructible handle
    // (e.g. StaticQueue_t* is an out-parameter, not a QueueHandle_t). Constructing it would emit a
    // type-mismatched assignment, so it is not a family FB1 builds - report it as skipped instead.
    if (t.rfind("Static", 0) == 0) return ObjectFamily::Unknown;
    if (contains(t, "List"))       return ObjectFamily::List;         // List_t, ListItem_t
    if (contains(t, "EventGroup")) return ObjectFamily::EventGroup;
    if (contains(t, "Semaphore"))  return ObjectFamily::Semaphore;    // unsupported in FB1 -> skipped
    if (contains(t, "Queue"))      return ObjectFamily::Queue;
    if (contains(t, "Timer"))      return ObjectFamily::Timer;
    if (contains(t, "Stream"))     return ObjectFamily::StreamBuffer;
    if (contains(t, "Task") || contains(t, "TCB")) return ObjectFamily::Task;
    return ObjectFamily::Unknown;
}

// The setup/teardown expressions the resolver stored for an object, by id.
std::string setup_of(const EnvironmentModel& m, const std::string& id) {
    for (const auto& a : m.setup_actions) if (a.target_id == id) return a.expression;
    return {};
}
std::string teardown_of(const EnvironmentModel& m, const std::string& id) {
    for (const auto& a : m.teardown_actions) if (a.target_id == id) return a.expression;
    return {};
}

}  // namespace

bool FixtureBuilder::supported(ObjectFamily f) noexcept {
    switch (f) {
        case ObjectFamily::Queue:
        case ObjectFamily::EventGroup:
        case ObjectFamily::List:
        case ObjectFamily::StreamBuffer:
        case ObjectFamily::Timer:         return true;
        default:                          return false;
    }
}

GeneratedFixture FixtureBuilder::build(const EnvironmentModel& model) {
    GeneratedFixture fx;
    for (const auto& obj : model.objects()) {
        const std::string sym = (obj.id.rfind("obj-", 0) == 0) ? obj.id.substr(4) : obj.id;
        const ObjectFamily fam = classify(obj.type_name);
        const std::string ctor = setup_of(model, obj.id);      // constructor or initializer
        const std::string dtor = teardown_of(model, obj.id);   // destructor (may be empty)

        if (!supported(fam) || ctor.empty()) {
            fx.skipped.push_back(sym + ": no FB1 construction template for type '" + obj.type_name + "'");
            continue;
        }

        FixtureBinding b;
        b.param_symbol = sym;
        b.family = fam;
        const std::string local = "cdi_fx_" + sym;

        switch (fam) {
            case ObjectFamily::Queue:
                // xQueueGenericCreate(length, itemSize, type=queueQUEUE_TYPE_BASE)
                b.bind_expr = ctor + "(4, sizeof(long), 0)";
                b.teardown_call = dtor;                            // vQueueDelete
                break;
            case ObjectFamily::EventGroup:
                b.bind_expr = ctor + "()";                         // xEventGroupCreate()
                b.teardown_call = dtor;                            // vEventGroupDelete
                break;
            case ObjectFamily::Timer:
                // (name, periodInTicks, autoReload, timerID, callback).
                //
                // The period must be NON-ZERO: the initialiser asserts on it
                // (`configASSERT( xTimerPeriodInTicks > 0 )`), and a zero would make the FIXTURE
                // halt before the CUT was ever reached - the fixture must not be the thing that
                // fails the test.
                //
                // NO TEARDOWN, deliberately. The public destructor is a macro over
                // xTimerGenericCommand, which POSTS a delete to the timer command queue and needs
                // the scheduler running to take effect. Calling it here would either block or
                // silently do nothing, so nothing is emitted rather than something that only looks
                // like cleanup. The allocation lives for the test process, which exits per test.
                b.bind_expr = ctor + "(\"cdi_fx\", 1, 0, 0, 0)";
                b.teardown_call = "";
                break;
            case ObjectFamily::StreamBuffer:
                // (bufferSizeBytes, triggerLevelBytes, type, sendCallback, receiveCallback).
                //
                // The resolver reports the GENERIC create, because the friendly two-argument
                // xStreamBufferCreate is a macro and macros are not functions the extractor can
                // see. The argument list therefore matches the generic form - the same reason the
                // Queue template above spells out xQueueGenericCreate's three arguments.
                //
                // type 0 == sbTYPE_STREAM_BUFFER (a stream, not a message buffer); null callbacks
                // mean no completion notification. Trigger level 1 makes the buffer readable as
                // soon as any byte arrives, so the fixture's own configuration never blocks a
                // receive under test.
                b.bind_expr = ctor + "(64, 1, 0, 0, 0)";
                b.teardown_call = dtor;                            // vStreamBufferDelete
                break;
            case ObjectFamily::List: {
                // caller-owned storage, initialised in place; the CUT parameter is a pointer to it.
                const bool item = contains(obj.type_name, "Item");
                const std::string storage_type = item ? "ListItem_t" : "List_t";
                b.extra_decl = storage_type + " " + local + ";";
                b.setup_stmt = ctor + "(&" + local + ");";         // vListInitialise / vListInitialiseItem
                b.bind_expr  = "&" + local;
                b.teardown_call = "";                              // no destructor
                break;
            }
            default:
                fx.skipped.push_back(sym + ": unsupported family");
                continue;
        }
        fx.bindings.push_back(std::move(b));
    }

    // If any bound object is heap-allocated (its constructor calls the port allocator), supply a
    // real malloc-backed heap so the constructor returns a valid object instead of the stubbed NULL.
    bool needs_heap = false;
    for (const auto& b : fx.bindings)
        if (b.family == ObjectFamily::Queue || b.family == ObjectFamily::EventGroup ||
            b.family == ObjectFamily::Timer || b.family == ObjectFamily::StreamBuffer ||
            b.family == ObjectFamily::Semaphore || b.family == ObjectFamily::Task)
            needs_heap = true;
    if (needs_heap) {
        fx.runtime =
            "/* FB1 fixture heap: real allocator so constructors return valid objects. */\n"
            "#include <stdlib.h>\n"
            "void * pvPortMalloc(size_t cdi_sz) { return malloc(cdi_sz); }\n"
            "void   vPortFree(void * cdi_p) { free(cdi_p); }\n";
        fx.provided = {"pvPortMalloc", "vPortFree"};
    }
    return fx;
}

}  // namespace cdi::environment
