// testmodel/authoring.h - user-initiated creation of test cases (WI-18).
//
// Duplication is the cheapest path from "the engine gave me a test near what I want" to "I have the
// test I want": copy it, change one input, keep everything else. It is only safe if the copy is a
// genuinely SEPARATE test - one whose results are its own and which regeneration will not delete.
//
// That is the whole of the work here. The copy is trivial; what it must NOT carry is not.

#pragma once

#include "testmodel/test_case.h"

#include <cstddef>
#include <string>

namespace cdi::testmodel {

// Duplicates project.cases[index], inserting the copy directly after the original, and returns the
// new case's index. Returns project.cases.size() unchanged if `index` is out of range.
//
// The copy is Origin::Manual with a freshly minted `uid`. Manual, not Edited, because nothing in the
// source produced it: a regenerating engine has no way to derive it and must therefore never treat
// its absence from generator output as a reason to remove it.
//
// EXECUTION HISTORY IS NOT CARRIED. It belongs to the runs of the original case, and a new test that
// has never executed must report as never executed. Copying history would let a duplicate display a
// pass it did not earn - and for a certification tool, evidence attributed to the wrong test is
// worse than no evidence, because it is indistinguishable from the real thing.
//
// `name` is made unique within the project, since the harness keys its CDI_RESULT lines by name;
// two cases sharing one name would have their verdicts silently merged.
std::size_t duplicate_case(TestProject& project, std::size_t index);

// Returns a name based on `desired` that no case in `project` currently uses.
[[nodiscard]] std::string unique_case_name(const TestProject& project, const std::string& desired);

}  // namespace cdi::testmodel
