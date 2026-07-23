#include "core/status.h"

namespace cdi::core {

const char* to_string(Status s) noexcept {
    switch (s) {
        case Status::Ok:                 return "ok";
        case Status::InvalidArgument:    return "invalid argument";
        case Status::InvalidState:       return "invalid state";
        case Status::NotFound:           return "not found";
        case Status::AlreadyExists:      return "already exists";
        case Status::OutOfRange:         return "out of range";
        case Status::OutOfMemory:        return "out of memory";
        case Status::IoError:            return "I/O error";
        case Status::Cancelled:          return "cancelled";
        case Status::Timeout:            return "timeout";
        case Status::DepthLimitExceeded: return "depth limit exceeded";
        case Status::NodeBudgetExceeded: return "node budget exceeded";
        case Status::MalformedInput:     return "malformed input";
        case Status::Unsupported:        return "unsupported";
        case Status::Internal:           return "internal error";
    }
    return "unknown status";
}

}  // namespace cdi::core
