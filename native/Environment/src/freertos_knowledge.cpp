#include "environment/freertos_knowledge.h"

namespace cdi::environment {

// Curated from the corpus (ADR-020, Task 2 - every entry is a function measured to exist in the
// FreeRTOS source). Constructor/initialiser/reset/destructor are the lifecycle-management APIs; a
// small set of operations is listed for role classification (not exhaustive).
ConstructorIndex make_freertos_constructor_index() {
    ConstructorIndex ix;

    // Queue (dynamic heap handle).
    ix.register_type({
        "QueueHandle_t", ObjectFamily::Queue,
        /*constructor*/ "xQueueCreate",
        /*initializer*/ "prvInitialiseNewQueue",
        /*reset*/       "xQueueGenericReset",
        /*destructor*/  "vQueueDelete",
        /*operations*/  {"xQueueReceive", "xQueueSend", "xQueuePeek", "uxQueueMessagesWaiting"},
        /*configurations*/ {"xQueueSend"},
    });

    // Semaphore - Queue-backed in FreeRTOS.
    ix.register_type({
        "SemaphoreHandle_t", ObjectFamily::Semaphore,
        "xSemaphoreCreateBinary", "prvInitialiseMutex", "", "vSemaphoreDelete",
        {"xSemaphoreTake", "xSemaphoreGive"}, {"xSemaphoreGive"},
    });

    // Task (dynamic; constructor fills a TaskHandle_t* out-param and bootstraps the kernel lists).
    ix.register_type({
        "TaskHandle_t", ObjectFamily::Task,
        "xTaskCreate", "prvInitialiseNewTask", "vTaskResetState", "vTaskDelete",
        {"vTaskSuspend", "vTaskResume", "uxTaskPriorityGet"}, {"vTaskPrioritySet"},
    });

    // Timer.
    ix.register_type({
        "TimerHandle_t", ObjectFamily::Timer,
        "xTimerCreate", "prvInitialiseNewTimer", "vTimerResetState", "xTimerDelete",
        {"xTimerStart", "xTimerStop", "xTimerGetPeriod"}, {"vTimerSetTimerID"},
    });

    // Event group.
    ix.register_type({
        "EventGroupHandle_t", ObjectFamily::EventGroup,
        "xEventGroupCreate", "", "", "vEventGroupDelete",
        {"xEventGroupWaitBits", "xEventGroupSetBits", "xEventGroupClearBits"}, {"xEventGroupSetBits"},
    });

    // Stream buffer.
    ix.register_type({
        "StreamBufferHandle_t", ObjectFamily::StreamBuffer,
        "xStreamBufferCreate", "prvInitialiseNewStreamBuffer", "xStreamBufferReset", "vStreamBufferDelete",
        {"xStreamBufferSend", "xStreamBufferReceive", "xStreamBufferBytesAvailable"}, {"xStreamBufferSend"},
    });

    // List / ListItem - caller-owned storage, initialised in place (no constructor/destructor).
    ix.register_type({
        "List_t", ObjectFamily::List,
        "", "vListInitialise", "", "",
        {"vListInsert", "vListInsertEnd", "uxListRemove"}, {"vListInsert"},
    });
    ix.register_type({
        "ListItem_t", ObjectFamily::List,
        "", "vListInitialiseItem", "", "",
        {"vListInsert"}, {},
    });

    return ix;
}

// EK1: minimal hints - ONLY the non-derivable residual (family labels keyed by the struct TAG the
// extractor canonicalises to, and a preferred constructor variant where the structural default is
// not the semantic one). No constructor enumeration. Empty would also be valid.
KnowledgeHints freertos_hints() {
    KnowledgeHints h;
    h.families = {
        {"QueueDefinition",      ObjectFamily::Queue},
        {"tskTaskControlBlock",  ObjectFamily::Task},
        {"tmrTimerControl",      ObjectFamily::Timer},
        {"EventGroupDef_t",      ObjectFamily::EventGroup},
        {"StreamBufferDef_t",    ObjectFamily::StreamBuffer},
        {"xLIST",                ObjectFamily::List},
        {"xLIST_ITEM",           ObjectFamily::List},
    };
    // A queue's structural "fewest-params" default would be a mutex/semaphore variant; prefer the
    // generic queue create for the Queue family.
    h.preferred_ctor = {
        {"QueueDefinition", "xQueueGenericCreate"},
    };
    return h;
}

}  // namespace cdi::environment
