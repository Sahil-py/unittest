// testmodel/json.h - FORWARDING SHIM (P0 Stage 0).
//
// The JSON facility was relocated to Core (core/json.h) so the Product layer can reuse it
// WITHOUT depending on an engine module, preserving the Product<->Engine boundary. This shim
// aliases the old namespace onto the new one so existing TestModel code (serialization.cpp:
// `using json::Value;`, `json::parse(...)`) compiles with zero source changes.
//
// New code should include "core/json.h" and use cdi::core::json directly.

#pragma once

#include "core/json.h"

namespace cdi::testmodel { namespace json = ::cdi::core::json; }
