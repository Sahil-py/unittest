#include "testmodel/identity.h"

#include "core/hash.h"

#include <algorithm>
#include <vector>

namespace cdi::testmodel {

namespace {

// A stub contributes to identity only through the parts that change BEHAVIOUR. Two cases with the
// same inputs but different stub returns really are different tests and must not collide.
//
// Expectations (expect_called / expected_call_count) are deliberately EXCLUDED: they are assertions
// ABOUT the test, not the stimulus that defines it. Folding them in would move a test's identity
// the moment a user tightened an expectation - which is precisely when the edit must be preserved.
std::string stub_part(const StubConfig& s) {
    std::string p = s.name;
    if (s.configure_return) p += ":ret=" + std::to_string(s.return_value);
    return p;
}

}  // namespace

void TestCase::mark_edited(std::string path) {
    if (path.empty()) return;
    auto at = std::lower_bound(edited_fields.begin(), edited_fields.end(), path);
    if (at != edited_fields.end() && *at == path) return;   // idempotent
    edited_fields.insert(at, std::move(path));
}

bool TestCase::is_edited(std::string_view path) const noexcept {
    return std::binary_search(edited_fields.begin(), edited_fields.end(), path,
                              [](std::string_view a, std::string_view b) { return a < b; });
}

std::string case_identity(const TestCase& tc) {
    std::vector<std::string> parts;
    parts.reserve(tc.inputs.size() + tc.stubs.size());

    // `target=value` is the form Expansion already uses for dedup - one spelling, not two.
    for (const InputValue& in : tc.inputs) parts.push_back("i:" + in.target + "=" + in.value);
    for (const StubConfig& st : tc.stubs) parts.push_back("s:" + stub_part(st));

    // Sorted: emission order is an implementation detail, and letting it reach identity would mean
    // regenerating the same source produced a different key.
    std::sort(parts.begin(), parts.end());

    std::string key = tc.cut;
    for (const std::string& p : parts) key += "|" + p;
    return key;
}

std::string compute_stable_key(const TestCase& tc) {
    const std::string id = case_identity(tc);

    core::Hasher h;
    h.write_string(id);
    const std::uint64_t v = h.finish();

    // Fixed-width lowercase hex. Fixed width so keys sort and diff predictably, and so a key can
    // never be mistaken for a name.
    static const char* kHex = "0123456789abcdef";
    std::string out(16, '0');
    for (int i = 15; i >= 0; --i) out[(std::size_t)i] = kHex[(v >> ((15 - i) * 4)) & 0xFu];
    return out;
}

}  // namespace cdi::testmodel
