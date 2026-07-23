// environment/knowledge_extractor.h - EK1: derive a ConstructorIndex from the program's SIGNATURES
// and TYPEDEFS instead of hand-curating it (ADR-023).
//
// The extractor is generic and read-only: it consumes a SignatureInventory (function signatures +
// typedefs - a projection of the frozen Analysis model, produced by a thin driver) and derives the
// constructor/initializer/destructor/reset knowledge STRUCTURALLY:
//   * constructor      = a function whose RETURN type resolves to an object handle (pointer to a
//                        struct tag)  -- purely structural, no names
//   * out-param ctor   = scalar-returning function with a T** out-parameter
//   * alias unification= typedefs collapse QueueHandle_t and Queue_t* onto the same struct TAG, so a
//                        Queue_t* parameter resolves to the same constructor (solves EM2b's Unknown)
//   * destructor/init/reset = the function taking the object whose NAME matches the role convention
//                        (structural free/write analysis is not in the signature projection, so the
//                        name is the available signal here - used only as a fallback)
//
// Non-derivable knowledge (family label, preferred create-variant, argument semantics) is supplied
// by an OPTIONAL, minimal hint set - an empty hint set is valid.
//
// The output is the SAME ConstructorIndex (EM2a); consumers cannot tell curated from extracted.
//
// DEPENDENCIES  Environment (ConstructorIndex) + standard library. No Analysis/Frontend dependency
//   (the driver projects the model to strings), so Environment stays a leaf.

#pragma once

#include "environment/constructor_index.h"

#include <string>
#include <vector>

namespace cdi::environment {

// One function's signature (types as source strings, e.g. "QueueHandle_t", "UBaseType_t").
struct ExtractorFunction {
    std::string              name;
    std::string              return_type;
    std::vector<std::string> param_types;
};

// One typedef: alias -> underlying (e.g. "QueueHandle_t" -> "struct QueueDefinition *";
// "Queue_t" -> "struct QueueDefinition").
struct ExtractorTypedef {
    std::string alias;
    std::string underlying;
};

// The projection of the program the extractor consumes.
struct SignatureInventory {
    std::vector<ExtractorFunction> functions;
    std::vector<ExtractorTypedef>  typedefs;
};

// Optional, minimal hints for what cannot be derived structurally. Empty is valid.
struct KnowledgeHints {
    std::vector<std::pair<std::string, ObjectFamily>> families;         // type-or-tag -> family label
    std::vector<std::pair<std::string, std::string>>  preferred_ctor;   // tag -> preferred constructor
    [[nodiscard]] bool empty() const noexcept { return families.empty() && preferred_ctor.empty(); }
};

class KnowledgeExtractor {
public:
    // Derive a ConstructorIndex from the inventory (+ optional hints).
    [[nodiscard]] static ConstructorIndex extract(const SignatureInventory& inv,
                                                  const KnowledgeHints& hints = {});

    // --- helpers exposed for testing ---
    // Canonical struct tag a type resolves to via the typedef chain, and its pointer depth.
    // tag is empty for scalars/builtins. E.g. "QueueHandle_t" -> {"QueueDefinition", 1};
    // "Queue_t *const" -> {"QueueDefinition", 1}; "const TickType_t" -> {"", 0}.
    struct TagRef { std::string tag; int pointer_depth = 0; };
    [[nodiscard]] static TagRef resolve_tag(
        std::string_view type,
        const std::vector<ExtractorTypedef>& typedefs);
};

}  // namespace cdi::environment
