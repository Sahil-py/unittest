// environment/freertos_knowledge.h - EM2a: the first curated domain provider.
//
// FreeRTOS constructor knowledge, isolated behind IObjectFactory so the generic Constructor
// Knowledge Layer and Analysis stay domain-free (ADR-020/021: FreeRTOS knowledge belongs in the
// Environment subsystem, never in Analysis). This provider exposes READ-ONLY knowledge only; it
// generates nothing - create() returns "" until a later fixture-generation milestone.
//
// The knowledge here is curated (the measured create/init/reset/destroy set from the corpus). A
// later milestone may DERIVE or augment it from the program model; the layer's shape is unchanged.

#pragma once

#include "environment/constructor_index.h"
#include "environment/knowledge_extractor.h"
#include "environment/object_factory.h"

namespace cdi::environment {

// Build the curated FreeRTOS constructor index (Queue/Semaphore/Task/Timer/EventGroup/StreamBuffer/
// List). Measured from the corpus (ADR-020, Task 2).
//
// NOTE (EK1/ADR-024): as of EK1 the PRIMARY population path is KnowledgeExtractor (derived from the
// program's signatures/typedefs). This curated index is retained as a bootstrap/fallback and as the
// fixture for the pre-EK1 EM2a/EM2b tests; it is no longer the production populator.
[[nodiscard]] ConstructorIndex make_freertos_constructor_index();

// EK1: the MINIMAL, OPTIONAL hint provider. Supplies ONLY what cannot be derived structurally -
// object-family labels and a preferred constructor variant. It does NOT enumerate constructors. An
// empty KnowledgeHints{} is a valid configuration (the extractor works with no hints).
[[nodiscard]] KnowledgeHints freertos_hints();

// An IObjectFactory that exposes the curated FreeRTOS knowledge. Read-only in EM2a.
class FreeRtosObjectFactory final : public IObjectFactory {
public:
    FreeRtosObjectFactory() : index_(make_freertos_constructor_index()) {}

    [[nodiscard]] bool supports(std::string_view type_name) const override {
        return index_.by_object_type(type_name) != nullptr;
    }
    // No fixture generation in EM2a.
    std::string create(std::string_view, std::string_view, EnvironmentModel&) const override {
        return {};
    }
    [[nodiscard]] std::vector<std::string> supported_object_types() const override {
        return index_.object_types();
    }
    [[nodiscard]] const ConstructorInfo* constructor_info(std::string_view type_name) const override {
        return index_.by_object_type(type_name);
    }
    [[nodiscard]] Lifecycle lifecycle(std::string_view type_name) const override {
        return index_.lifecycle(type_name);
    }

    [[nodiscard]] const ConstructorIndex& index() const noexcept { return index_; }

private:
    ConstructorIndex index_;
};

}  // namespace cdi::environment
