// product/product.h - the Product layer's root header.
//
// WHAT THIS MODULE IS
//   The Product layer (Canonical Architecture: the declarative, persisted, user-editable layer that
//   configures the frozen engine). This is the home of TestEnvironment and its lifecycle in later
//   P0 stages. Stage 1 establishes the module ONLY - no product objects, no behavior yet.
//
// BOUNDARY (enforced structurally)
//   Product depends on Core ONLY. It must never depend on an engine module (TestModel, Analysis,
//   Generation, ...) or on the Engine ABI. JSON lives in Core (core/json.h) precisely so Product can
//   reuse it without crossing that boundary.
//
// DEPENDENCIES  Standard library only (Stage 1).

#pragma once

namespace cdi::product {

// Stage-1 module-presence marker: a single trivial, linkable symbol that proves the module compiles
// and links into the build and test infrastructure. It carries no behavior and will sit alongside
// the real Product objects introduced from Stage 2 onward; it is not a placeholder to be deleted.
[[nodiscard]] const char* module_id() noexcept;

}  // namespace cdi::product
