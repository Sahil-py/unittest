//==============================================================================
// FB1 - FixtureBuilder. Turns an EnvironmentModel into a GeneratedFixture (construct-before /
// destroy-after), and the renderer emits it. These tests validate the builder per family, its
// failure handling (skip + report, never guess), determinism, and that the renderer emits the
// fixture bound to the CUT parameter. No generation behaviour changes when the fixture is empty.
//==============================================================================

#include "environment/environment_model.h"
#include "environment/fixture_builder.h"
#include "testmodel/renderer.h"
#include "testmodel/test_case.h"

#include "test_harness.h"

using namespace cdi::environment;

namespace {

EnvironmentModel model_with(const char* id, const char* type, const char* ctor, const char* dtor) {
    EnvironmentModel em;
    em.add_object({id, type, std::string("cdi_env_") + id, {}});
    em.setup_actions.push_back({1, "call", id, ctor});
    if (dtor && *dtor) em.teardown_actions.push_back({2, "call", id, dtor});
    return em;
}

void test_fb1_queue_eventgroup_list() {
    TEST("FB1: Queue/EventGroup/List objects build correct construct+teardown fixtures");
    // Queue: constructed with default args, deleted after.
    GeneratedFixture q = FixtureBuilder::build(model_with("obj-xQueue", "QueueHandle_t", "xQueueGenericCreate", "vQueueDelete"));
    REQUIRE(q.bindings.size() == 1);
    CHECK(q.bindings[0].param_symbol == "xQueue");
    CHECK(q.bindings[0].bind_expr == "xQueueGenericCreate(4, sizeof(long), 0)");
    CHECK(q.bindings[0].teardown_call == "vQueueDelete");
    CHECK(q.bindings[0].extra_decl.empty());

    // EventGroup: no-arg create, deleted after.
    GeneratedFixture e = FixtureBuilder::build(model_with("obj-eg", "EventGroupHandle_t", "xEventGroupCreate", "vEventGroupDelete"));
    REQUIRE(e.bindings.size() == 1);
    CHECK(e.bindings[0].bind_expr == "xEventGroupCreate()");
    CHECK(e.bindings[0].teardown_call == "vEventGroupDelete");

    // List: caller-owned storage, initialised in place, bound by address, no teardown.
    GeneratedFixture l = FixtureBuilder::build(model_with("obj-pxList", "List_t", "vListInitialise", ""));
    REQUIRE(l.bindings.size() == 1);
    CHECK(l.bindings[0].extra_decl == "List_t cdi_fx_pxList;");
    CHECK(l.bindings[0].setup_stmt == "vListInitialise(&cdi_fx_pxList);");
    CHECK(l.bindings[0].bind_expr == "&cdi_fx_pxList");
    CHECK(l.bindings[0].teardown_call.empty());
}

void test_fb1_unsupported_is_skipped_not_guessed() {
    TEST("FB1: unsupported families are skipped and reported, never guessed");
    // Task is still outside the supported set: constructing one requires a stack, a TCB and a
    // scheduler to own it, which is not object construction. Timer USED to stand here - it became
    // constructible when the Timer family was added, so the boundary moved rather than the rule
    // changing. Whatever is unsupported must still be skipped WITH a reason, never guessed at.
    GeneratedFixture t = FixtureBuilder::build(
        model_with("obj-tsk", "TaskHandle_t", "xTaskCreate", "vTaskDelete"));
    CHECK(t.bindings.empty());
    REQUIRE(t.skipped.size() == 1);
    CHECK(t.skipped[0].find("tsk") != std::string::npos);

    CHECK(FixtureBuilder::build(EnvironmentModel{}).empty());   // empty model -> empty fixture
    CHECK(!FixtureBuilder::supported(ObjectFamily::Task));
    CHECK(!FixtureBuilder::supported(ObjectFamily::Semaphore));

    // The families FB1 can construct, pinned so the set is changed deliberately, never by accident.
    CHECK(FixtureBuilder::supported(ObjectFamily::Queue));
    CHECK(FixtureBuilder::supported(ObjectFamily::EventGroup));
    CHECK(FixtureBuilder::supported(ObjectFamily::List));
    CHECK(FixtureBuilder::supported(ObjectFamily::StreamBuffer));
    CHECK(FixtureBuilder::supported(ObjectFamily::Timer));
}

void test_fb1_deterministic() {
    TEST("FB1: identical models produce identical fixtures");
    auto m = [] { return model_with("obj-xQueue", "QueueHandle_t", "xQueueGenericCreate", "vQueueDelete"); };
    GeneratedFixture a = FixtureBuilder::build(m());
    GeneratedFixture b = FixtureBuilder::build(m());
    REQUIRE(a.bindings.size() == b.bindings.size());
    CHECK(a.bindings[0].bind_expr == b.bindings[0].bind_expr);
    CHECK(a.bindings[0].teardown_call == b.bindings[0].teardown_call);
}

// The renderer emits the fixture: construct before the CUT, destroy after; unbound params unchanged.
void test_fb1_renderer_emits_fixture() {
    TEST("FB1: renderer constructs the object before the CUT and destroys it after");
    using namespace cdi::testmodel;
    TestProject p;
    p.source_unit = "u.c";
    CutInfo ci;
    ci.name = "xQueueReceive";
    ci.returns_void = false; ci.returns_scalar = true; ci.return_type_text = "BaseType_t";
    ci.params.push_back({"xQueue", "QueueHandle_t", "QueueHandle_t cdi_p0"});
    ci.params.push_back({"pvBuffer", "void *", "void * cdi_p1"});
    ci.source = "BaseType_t xQueueReceive(QueueHandle_t q, void* b){ return 0; }\n";
    ci.fixture.bindings.push_back({"xQueue", ObjectFamily::Queue, "", "", "xQueueGenericCreate(4, sizeof(long), 0)", "vQueueDelete"});
    p.cuts.push_back(ci);
    TestCase tc; tc.name = "t1"; tc.cut = "xQueueReceive";
    p.cases.push_back(tc);

    std::string harness = render_suite(p, "", "");
    CHECK(harness.find("cdi_p0 = xQueueGenericCreate(4, sizeof(long), 0);") != std::string::npos);
    CHECK(harness.find("vQueueDelete(cdi_p0);") != std::string::npos);
    CHECK(harness.find("void * cdi_p1 = {0};") != std::string::npos);   // unbound param unchanged
    // construction precedes the call precedes teardown
    auto ctor = harness.find("xQueueGenericCreate");
    auto call = harness.find("xQueueReceive(cdi_p0");
    auto down = harness.find("vQueueDelete(cdi_p0)");
    CHECK(ctor < call);
    CHECK(call < down);
}

}  // namespace

void run_fb1_tests() {
    test_fb1_queue_eventgroup_list();
    test_fb1_unsupported_is_skipped_not_guessed();
    test_fb1_deterministic();
    test_fb1_renderer_emits_fixture();
}
