#include "testmodel/authoring.h"

#include "testmodel/identity.h"

#include <string>
#include <unordered_set>

namespace cdi::testmodel {

std::string unique_case_name(const TestProject& project, const std::string& desired) {
    std::unordered_set<std::string> taken;
    for (const TestCase& c : project.cases) taken.insert(c.name);
    if (taken.find(desired) == taken.end()) return desired;
    for (int n = 2; n < 100000; ++n) {
        std::string candidate = desired + "_" + std::to_string(n);
        if (taken.find(candidate) == taken.end()) return candidate;
    }
    return desired + "_copy";
}

std::size_t duplicate_case(TestProject& project, std::size_t index) {
    if (index >= project.cases.size()) return project.cases.size();

    TestCase copy = project.cases[index];   // by value BEFORE any insert - insert may reallocate

    copy.name = unique_case_name(project, project.cases[index].name + "_copy");

    // A duplicate is a new test, not a second view of an old one.
    copy.origin = TestCase::Origin::Manual;
    copy.history.clear();
    copy.last_result = ExecutionRecord::Result::Unknown;
    copy.coverage = CoverageMeta{};   // measured from the original's runs; not this case's evidence

    // `stable_key` is content-derived and the copy's content is (so far) identical to the original's,
    // so the two agree. That is correct and harmless: `identity()` prefers `uid`, and the copy has a
    // distinct one. Recomputed rather than inherited so the invariant "stable_key describes THIS
    // case's content" holds from the first moment, before any edit moves it.
    copy.stable_key = compute_stable_key(copy);

    // Minted from the NAME, which is already unique, rather than from the content key - two
    // duplicates of the same case have identical content and would otherwise collide, silently
    // merging into one identity the first time edits were preserved across a regeneration.
    copy.uid = "manual-" + copy.name;

    project.cases.insert(project.cases.begin() + static_cast<std::ptrdiff_t>(index) + 1,
                         std::move(copy));
    return index + 1;
}

}  // namespace cdi::testmodel
