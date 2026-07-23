//==============================================================================
// EM2b - ConstructorResolver (report-only). Resolves the runtime objects a CUT needs, using the
// Constructor Knowledge Layer, and can populate an in-memory EnvironmentModel. Generates NO
// fixtures/harness code and changes NO behaviour. Includes an optional full-corpus measurement
// gated on CDI_EM2B_CORPUS (a TSV of "cut<TAB>type;type;..."), so the REAL resolver runs over the
// REAL failing corpus when that file is provided.
//==============================================================================

#include "environment/constructor_resolver.h"
#include "environment/freertos_knowledge.h"

#include "test_harness.h"

#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace cdi::environment;

namespace {

ConstructorResolver make_resolver(const ConstructorIndex& ix) { return ConstructorResolver(ix); }

// The required demonstration (Task 2).
void test_em2b_required_resolutions() {
    TEST("EM2b: QueueHandle_t/List_t/TaskHandle_t parameters resolve to their constructors");
    ConstructorIndex ix = make_freertos_constructor_index();
    ConstructorResolver r = make_resolver(ix);

    CutResolution q = r.resolve("xQueueReceive", {{"xQueue", "QueueHandle_t"}, {"pvBuffer", "void *"},
                                                  {"xTicksToWait", "TickType_t"}});
    // one resolved object (the queue), one unsupported (buffer), scalar excluded
    REQUIRE(q.objects.size() == 2);
    CHECK(q.resolved == 1); CHECK(q.unsupported == 1);
    const ResolvedObject& qo = q.objects[0];
    CHECK(qo.base_type == "QueueHandle_t");
    CHECK(qo.family == ObjectFamily::Queue);
    CHECK(qo.constructor == "xQueueCreate");
    CHECK(qo.destructor  == "vQueueDelete");
    CHECK(qo.status == ResolutionStatus::Resolved);

    CutResolution l = r.resolve("vListInsert", {{"pxList", "List_t *const"}, {"pxItem", "ListItem_t *const"}});
    CHECK(l.resolved == 2);
    CHECK(l.objects[0].base_type == "List_t");
    CHECK(l.objects[0].initializer == "vListInitialise");
    CHECK(l.objects[0].constructor.empty());     // caller-owned storage

    CutResolution t = r.resolve("vTaskSuspend", {{"xTaskToSuspend", "TaskHandle_t"}});
    CHECK(t.resolved == 1);
    CHECK(t.objects[0].constructor == "xTaskCreate");
    CHECK(t.objects[0].destructor  == "vTaskDelete");
    CHECK(t.fully_resolved());
}

// Confidence classification (Task 3): resolved / unknown / unsupported, never a guess.
void test_em2b_confidence_classification() {
    TEST("EM2b: confidence is resolved/unknown/unsupported; scalars are not objects");
    ConstructorIndex ix = make_freertos_constructor_index();
    ConstructorResolver r = make_resolver(ix);

    // internal struct pointer not in the curated index -> Unknown (object, no known constructor)
    CutResolution u = r.resolve("prvCopyDataToQueue", {{"pxQueue", "Queue_t *const"}, {"pvItem", "const void *"}});
    CHECK(u.unknown == 1);        // Queue_t* is object-like but not indexed
    CHECK(u.unsupported == 1);    // const void* buffer
    CHECK(u.resolved == 0);

    // a callback -> Unsupported (stub, not constructor)
    CutResolution cb = r.resolve("xStreamBufferCreate",
                                 {{"cb", "StreamBufferCallbackFunction_t"}, {"n", "size_t"}});
    CHECK(cb.unsupported == 1);   // the callback
    CHECK(cb.resolved == 0);      // size_t is scalar (excluded)

    // pure scalars -> no objects at all
    CutResolution s = r.resolve("vTaskDelay", {{"xTicksToDelay", "const TickType_t"}});
    CHECK(s.objects.empty());
}

// Task 5: populate an EnvironmentModel in memory (no serialization, no generation).
void test_em2b_populate_environment_model() {
    TEST("EM2b: populate builds an in-memory EnvironmentModel (object + setup + teardown)");
    ConstructorIndex ix = make_freertos_constructor_index();
    ConstructorResolver r = make_resolver(ix);

    CutResolution res = r.resolve("xQueueReceive", {{"xQueue", "QueueHandle_t"}, {"buf", "void *"},
                                                    {"t", "TickType_t"}});
    EnvironmentModel em;
    r.populate(res, em);

    CHECK(em.object_count() == 1);                        // only the resolved queue
    const ObjectInstance* q = em.find_object("obj-xQueue");
    REQUIRE(q != nullptr);
    CHECK(q->type_name == "QueueHandle_t");
    CHECK(q->instance_name == "cdi_env_xQueue");
    REQUIRE(em.setup_actions.size() == 1);
    CHECK(em.setup_actions[0].expression == "xQueueCreate");   // metadata, not generated code
    REQUIRE(em.teardown_actions.size() == 1);
    CHECK(em.teardown_actions[0].expression == "vQueueDelete");
    // unresolved objects are never added (buffer skipped)
    CHECK(em.find_object("obj-buf") == nullptr);
}

// Optional: run the REAL resolver over the REAL failing corpus when CDI_EM2B_CORPUS points to a TSV.
void test_em2b_corpus_measurement() {
    TEST("EM2b: (optional) full failing-corpus resolution measurement via CDI_EM2B_CORPUS");
    const char* path = std::getenv("CDI_EM2B_CORPUS");
    if (!path || !*path) { CHECK(true); return; }         // not provided -> no-op pass
    std::ifstream in(path);
    if (!in) { CHECK(true); return; }

    ConstructorIndex ix = make_freertos_constructor_index();
    ConstructorResolver r = make_resolver(ix);

    int cuts = 0, examined = 0, resolved = 0, ambiguous = 0, unknown = 0, unsupported = 0;
    int fully = 0;
    std::map<std::string, int> resolved_by_family;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        auto tab = line.find('\t');
        std::string cut = line.substr(0, tab);
        std::string types = (tab == std::string::npos) ? "" : line.substr(tab + 1);
        std::vector<ConstructorResolver::Binding> params;
        std::stringstream ss(types); std::string ty; int i = 0;
        while (std::getline(ss, ty, ';')) if (!ty.empty()) params.push_back({"p" + std::to_string(i++), ty});
        CutResolution res = r.resolve(cut, params);
        ++cuts;
        examined += (int)res.objects.size();
        resolved += res.resolved; ambiguous += res.ambiguous;
        unknown += res.unknown;   unsupported += res.unsupported;
        if (res.fully_resolved()) ++fully;
        for (const auto& o : res.objects)
            if (o.status == ResolutionStatus::Resolved) resolved_by_family[to_string(o.family)]++;
    }
    std::printf("  EM2B_CORPUS cuts=%d fully_resolved=%d | objects examined=%d resolved=%d "
                "ambiguous=%d unknown=%d unsupported=%d\n",
                cuts, fully, examined, resolved, ambiguous, unknown, unsupported);
    for (const auto& [fam, n] : resolved_by_family)
        std::printf("  EM2B_FAMILY %-14s %d\n", fam.c_str(), n);
    CHECK(cuts > 0);
    CHECK(resolved > 0);
}

}  // namespace

void run_em2b_tests() {
    test_em2b_required_resolutions();
    test_em2b_confidence_classification();
    test_em2b_populate_environment_model();
    test_em2b_corpus_measurement();
}
