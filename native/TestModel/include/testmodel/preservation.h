// testmodel/preservation.h - regeneration must not destroy user edits (WI-05).
//
// Regeneration currently replaces a project's cases wholesale. That is correct while every case is
// engine-owned and catastrophic the moment one is not: an engineer's expected value, the one thing
// in the whole suite that encodes what the code SHOULD do, is silently replaced by what it DOES do.
//
// The rule, and it is narrow on purpose:
//
//   * a field the user EDITED is preserved (WI-04 records which)
//   * every other field takes the engine's new value - so an edit is not a decision to stop
//     receiving generator improvements
//   * a MANUAL test is never touched, and is carried across because the engine will never
//     regenerate something it did not author
//
// Matching is by CONTENT KEY (WI-01). When the engine changes a case's inputs its key moves and it
// will not match - that case is a genuine 3-way merge and belongs to WI-06. This file does not
// guess at it; it reports the count so the gap is visible rather than silent.

#pragma once

#include "testmodel/test_case.h"

#include <cstddef>

namespace cdi::testmodel {

// What preservation did. Counts only - the detail lives on the cases themselves.
struct PreservationReport {
    std::size_t matched = 0;            // regenerated cases that existed before
    std::size_t fields_preserved = 0;   // individual edited fields carried forward
    std::size_t manual_carried = 0;     // Manual cases the engine would otherwise have dropped
    std::size_t orphaned = 0;           // Manual cases whose CUT no longer exists in the source
    std::size_t unmatched_edits = 0;    // edited cases whose content key moved - WI-06 territory
};

// Carries user-owned state from `previous` into the freshly generated `regenerated`, in place.
//
// `regenerated` is the engine's new output and is otherwise authoritative.
PreservationReport preserve_edits(TestProject& regenerated, const TestProject& previous);

}  // namespace cdi::testmodel
