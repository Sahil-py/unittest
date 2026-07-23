#include "testmodel/preservation.h"

#include "testmodel/identity.h"

#include <unordered_map>
#include <unordered_set>

namespace cdi::testmodel {

namespace {

// Carry ONE edited field. Explicit per field rather than a whole-struct copy: copying the oracle
// wholesale would drag the previous run's expected GLOBALS and classification along with the one
// value the user actually set, quietly reinstating stale expectations they never authored.
void carry_field(const TestCase& from, TestCase& to, const std::string& path,
                 std::size_t& preserved) {
    if (path == "oracle.expected_return") {
        to.oracle.has_expected_return = from.oracle.has_expected_return;
        to.oracle.expected_return     = from.oracle.expected_return;
        to.oracle.kind                = from.oracle.kind;   // User/Specification, not Golden
        ++preserved;
        return;
    }
    if (path == "oracle.user_expression") {
        to.oracle.user_expression = from.oracle.user_expression;
        to.oracle.kind            = from.oracle.kind;
        ++preserved;
        return;
    }
    // An unrecognised path is NOT silently dropped: it is carried as a mark so the field stays
    // flagged as user-owned even though this version does not know how to move its value. A future
    // version that understands it will still see the edit; forgetting it here would lose that
    // knowledge permanently and invisibly.
    to.mark_edited(path);
}

}  // namespace

PreservationReport preserve_edits(TestProject& regenerated, const TestProject& previous) {
    PreservationReport rep;

    // Index the previous cases by every identity they answer to. A case can be found by its content
    // key OR its uid: the uid is what survives when the engine later changes the inputs.
    std::unordered_map<std::string, const TestCase*> prior;
    for (const TestCase& tc : previous.cases) {
        if (!tc.stable_key.empty()) prior.emplace(tc.stable_key, &tc);
        if (!tc.uid.empty())        prior.emplace(tc.uid, &tc);
    }

    std::unordered_set<const TestCase*> consumed;

    for (TestCase& fresh : regenerated.cases) {
        const TestCase* old = nullptr;
        if (auto it = prior.find(fresh.stable_key); it != prior.end()) old = it->second;
        else if (!fresh.uid.empty()) {
            if (auto u = prior.find(fresh.uid); u != prior.end()) old = u->second;
        }
        if (old == nullptr) continue;

        consumed.insert(old);
        ++rep.matched;
        if (!old->user_owned()) continue;   // engine-owned: the new version wins entirely

        // Identity and provenance survive, so the NEXT regeneration can find this case too.
        fresh.origin        = old->origin;
        fresh.uid           = old->uid;
        fresh.edited_fields = old->edited_fields;

        for (const std::string& path : old->edited_fields)
            carry_field(*old, fresh, path, rep.fields_preserved);
    }

    // MANUAL cases the engine did not reproduce. It never will - it did not author them - so
    // dropping them would delete user-written tests on every regeneration.
    std::unordered_set<std::string> live_cuts;
    for (const CutInfo& c : regenerated.cuts) live_cuts.insert(c.name);

    for (const TestCase& tc : previous.cases) {
        if (consumed.count(&tc)) continue;

        if (tc.origin == TestCase::Origin::Manual) {
            TestCase carried = tc;
            // A manual test whose function no longer exists is ORPHANED, not deleted. Deleting it
            // would destroy user work because someone renamed a function; keeping it silently would
            // leave a test that can never compile. It is kept and COUNTED so the caller can say so.
            if (!live_cuts.count(carried.cut)) ++rep.orphaned;
            regenerated.cases.push_back(std::move(carried));
            ++rep.manual_carried;
            continue;
        }

        // An EDITED case the regenerated set does not contain: its content key moved because the
        // engine changed its inputs. Reattaching it is a 3-way merge (WI-06), not something to
        // guess at here - but it is counted, so the gap is visible rather than a silent loss.
        if (tc.origin == TestCase::Origin::Edited) ++rep.unmatched_edits;
    }

    return rep;
}

}  // namespace cdi::testmodel
