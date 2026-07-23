#include "core/version.h"

namespace cdi::core {
namespace {
constexpr std::uint16_t kMajor = 0;
constexpr std::uint16_t kMinor = 1;
constexpr std::uint16_t kPatch = 0;
}  // namespace

Version version() noexcept { return Version{kMajor, kMinor, kPatch}; }

const char* version_string() noexcept { return "0.1.0"; }

}  // namespace cdi::core
