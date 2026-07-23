//==============================================================================
// EM2a - Constructor Knowledge Layer. A read-only store of derived knowledge (constructor index,
// API roles, object families, lifecycle) exposed through IObjectFactory. INFRASTRUCTURE ONLY:
// no fixture generation, no Analysis/Generation/Execution change. These tests validate lookups
// against the curated (measured) FreeRTOS knowledge.
//==============================================================================

#include "environment/constructor_index.h"
#include "environment/freertos_knowledge.h"

#include "test_harness.h"

using namespace cdi::environment;

namespace {

// The required demonstration: type -> constructor/destructor lookups.
void test_em2a_required_lookups() {
    TEST("EM2a: QueueHandle_t/List_t/TaskHandle_t resolve to their constructor knowledge");
    ConstructorIndex ix = make_freertos_constructor_index();

    const ConstructorInfo* q = ix.by_object_type("QueueHandle_t");
    REQUIRE(q != nullptr);
    CHECK(q->constructor == "xQueueCreate");
    CHECK(q->destructor  == "vQueueDelete");
    CHECK(q->family == ObjectFamily::Queue);

    const ConstructorInfo* l = ix.by_object_type("List_t");
    REQUIRE(l != nullptr);
    CHECK(l->initializer == "vListInitialise");
    CHECK(!l->has_constructor());          // caller-owned storage, initialised in place
    CHECK(!l->has_destructor());
    CHECK(l->family == ObjectFamily::List);

    const ConstructorInfo* t = ix.by_object_type("TaskHandle_t");
    REQUIRE(t != nullptr);
    CHECK(t->constructor == "xTaskCreate");
    CHECK(t->destructor  == "vTaskDelete");
    CHECK(t->family == ObjectFamily::Task);
}

// Reverse lookups: by constructor / destructor / initializer / reset.
void test_em2a_reverse_lookups() {
    TEST("EM2a: reverse lookups by constructor/destructor/initializer/reset resolve the type");
    ConstructorIndex ix = make_freertos_constructor_index();

    const ConstructorInfo* a = ix.by_constructor("xQueueCreate");
    REQUIRE(a != nullptr); CHECK(a->object_type == "QueueHandle_t");
    const ConstructorInfo* b = ix.by_destructor("vStreamBufferDelete");
    REQUIRE(b != nullptr); CHECK(b->object_type == "StreamBufferHandle_t");
    const ConstructorInfo* c = ix.by_initializer("vListInitialiseItem");
    REQUIRE(c != nullptr); CHECK(c->object_type == "ListItem_t");
    const ConstructorInfo* d = ix.by_reset("xStreamBufferReset");
    REQUIRE(d != nullptr); CHECK(d->object_type == "StreamBufferHandle_t");

    CHECK(ix.by_object_type("NotAType") == nullptr);
    CHECK(ix.by_constructor("nope") == nullptr);
}

// API-role classification for arbitrary functions.
void test_em2a_api_roles() {
    TEST("EM2a: role_of classifies constructor/destructor/init/reset/operation/config/unknown");
    ConstructorIndex ix = make_freertos_constructor_index();
    CHECK(ix.role_of("xTimerCreate")       == ApiRole::Constructor);
    CHECK(ix.role_of("vQueueDelete")       == ApiRole::Destructor);
    CHECK(ix.role_of("vListInitialise")    == ApiRole::Initializer);
    CHECK(ix.role_of("xQueueGenericReset") == ApiRole::Reset);
    CHECK(ix.role_of("xQueueReceive")      == ApiRole::Operation);
    CHECK(ix.role_of("vTaskPrioritySet")   == ApiRole::Configuration);   // config-only function
    CHECK(ix.role_of("some_random_fn")     == ApiRole::Unknown);
}

// Lifecycle metadata: construct -> operate -> destroy (or initialise -> operate for List).
void test_em2a_lifecycle() {
    TEST("EM2a: lifecycle is ordered construct/init -> operate -> destroy");
    ConstructorIndex ix = make_freertos_constructor_index();

    Lifecycle q = ix.lifecycle("QueueHandle_t");
    REQUIRE(q.stages.size() == 3);
    CHECK(q.stages[0].role == ApiRole::Constructor); CHECK(q.stages[0].function == "xQueueCreate");
    CHECK(q.stages[1].role == ApiRole::Operation);   CHECK(q.stages[1].function.empty());   // the CUT
    CHECK(q.stages[2].role == ApiRole::Destructor);  CHECK(q.stages[2].function == "vQueueDelete");

    Lifecycle l = ix.lifecycle("List_t");            // no destructor -> 2 stages, initialise first
    REQUIRE(l.stages.size() == 2);
    CHECK(l.stages[0].role == ApiRole::Initializer); CHECK(l.stages[0].function == "vListInitialise");
    CHECK(l.stages[1].role == ApiRole::Operation);

    CHECK(ix.lifecycle("Unknown").empty());
}

// The knowledge is exposed through the extended IObjectFactory (Task 5), still generating nothing.
void test_em2a_factory_exposes_knowledge_no_generation() {
    TEST("EM2a: IObjectFactory exposes types/constructor_info/lifecycle and create() stays inert");
    FreeRtosObjectFactory f;
    CHECK(f.supports("QueueHandle_t"));
    CHECK(!f.supports("int"));
    CHECK(f.supported_object_types().size() == 8);   // Queue,Semaphore,Task,Timer,Event,Stream,List,ListItem

    const ConstructorInfo* q = f.constructor_info("QueueHandle_t");
    REQUIRE(q != nullptr);
    CHECK(q->constructor == "xQueueCreate");
    CHECK(f.lifecycle("TaskHandle_t").stages.size() == 3);

    // create() generates NO fixture in EM2a.
    EnvironmentModel em;
    CHECK(f.create("QueueHandle_t", "q1", em).empty());
    CHECK(em.empty());                               // model untouched -> no generation
}

}  // namespace

void run_em2a_tests() {
    test_em2a_required_lookups();
    test_em2a_reverse_lookups();
    test_em2a_api_roles();
    test_em2a_lifecycle();
    test_em2a_factory_exposes_knowledge_no_generation();
}
