#include "core/graph_traversal.h"

namespace cdi::core {

const char* to_string(TraversalOutcome o) noexcept {
    switch (o) {
        case TraversalOutcome::Completed:          return "completed";
        case TraversalOutcome::DepthLimitExceeded: return "depth limit exceeded";
        case TraversalOutcome::NodeBudgetExceeded: return "node budget exceeded";
        case TraversalOutcome::Cancelled:          return "cancelled";
    }
    return "unknown";
}

}  // namespace cdi::core
