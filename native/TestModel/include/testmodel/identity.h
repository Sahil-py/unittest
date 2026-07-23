// testmodel/identity.h - what makes a test case THAT test case (WI-01).
//
// ONE definition, here, because there were nearly two. `import_golden` had already grown a private
// `case_identity()` in the engine facade - a workaround for positional ids - and `stable_key` would
// have been a second, subtly different answer to the same question. Two identity systems drift, and
// the drift only shows up when a baseline silently fails to reattach.
//
// This project has been bitten by exactly that shape before: `assignable` and `settable` disagreed
// about typedef stripping, and whole functions collapsed to a single test because of it.

#pragma once

#include "testmodel/test_case.h"

#include <string>

namespace cdi::testmodel {

// The canonical, human-readable identity of a test case.
//
// Content, never position: the function under test, its INPUTS, and its STUB configuration - the
// three things a test's meaning is actually a function of. `id` and `name` are excluded on purpose;
// they move when a neighbouring test is inserted or deleted, which is the defect this exists to fix.
//
// Inputs and stubs are SORTED. The order they happen to be emitted in carries no meaning, and
// letting it affect identity would make regeneration produce a different key for the same test.
[[nodiscard]] std::string case_identity(const TestCase& tc);

// A compact, stable digest of `case_identity`. This is what is persisted as TestCase::stable_key.
//
// Deterministic across runs and processes: the same source must regenerate the same key, or edits
// cannot be reattached - which is the entire point.
[[nodiscard]] std::string compute_stable_key(const TestCase& tc);

}  // namespace cdi::testmodel
