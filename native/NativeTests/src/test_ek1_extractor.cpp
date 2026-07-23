//==============================================================================
// EK1 - KnowledgeExtractor. Derives the ConstructorIndex from SIGNATURES + TYPEDEFS instead of
// hand-curated registrations (ADR-023/024). Structural unit tests prove the rules; an env-gated
// measurement runs the SAME EM2b ConstructorResolver over the SAME 154-CUT corpus against the
// EXTRACTED index and compares to the ADR-022 baseline. Report-only: no generation, no behaviour
// change; the ConstructorResolver and its tests are untouched.
//   Env: EK1_FUNCTIONS (name\tret\tp;p), EK1_TYPEDEFS (alias\tunderlying), CDI_EM2B_CORPUS (cut\tp;p)
//==============================================================================

#include "environment/constructor_resolver.h"
#include "environment/freertos_knowledge.h"
#include "environment/knowledge_extractor.h"

#include "test_harness.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace cdi::environment;

namespace {

std::vector<std::string> split(const std::string& s, char d) {
    std::vector<std::string> out; std::stringstream ss(s); std::string t;
    while (std::getline(ss, t, d)) out.push_back(t);
    return out;
}

// Structural rules on a small synthetic inventory (no FreeRTOS names hardcoded in the extractor).
void test_ek1_structural_rules() {
    TEST("EK1: constructor by return type, alias unification, pairing, primary selection");
    SignatureInventory inv;
    inv.typedefs = {
        {"QHandle", "struct QDef *"},   // handle
        {"Q_t",     "struct QDef"},     // internal struct - SAME tag
        {"TickType_t", "unsigned long"} // scalar
    };
    inv.functions = {
        {"createQ",    "QHandle", {"int", "int"}},                        // ctor by return type
        {"createQBig", "QHandle", {"int", "int", "int", "StaticQ_t *"}},  // static variant (not preferred)
        {"deleteQ",    "void",    {"QHandle"}},                           // destructor (name)
        {"resetQ",     "void",    {"QHandle"}},                           // reset (name)
        {"sendQ",      "void",    {"QHandle", "void *"}},                 // operation
        {"tickWait",   "void",    {"TickType_t"}},                        // scalar-only, ignored
    };
    // alias unification: QHandle and Q_t* resolve to the SAME struct tag
    CHECK(KnowledgeExtractor::resolve_tag("QHandle", inv.typedefs).tag == "QDef");
    CHECK(KnowledgeExtractor::resolve_tag("Q_t *const", inv.typedefs).tag == "QDef");

    ConstructorIndex ix = KnowledgeExtractor::extract(inv);
    const ConstructorInfo* q = ix.by_object_type("QHandle");
    REQUIRE(q != nullptr);
    CHECK(q->constructor == "createQ");        // dynamic, fewest params (not the Static variant)
    CHECK(q->destructor  == "deleteQ");
    CHECK(q->reset       == "resetQ");
    // the alias resolves to the same knowledge (this is the EM2b "Unknown" fix)
    const ConstructorInfo* q2 = ix.by_object_type("Q_t");
    REQUIRE(q2 != nullptr);
    CHECK(q2->constructor == "createQ");
}

void test_ek1_outparam_and_initializer() {
    TEST("EK1: out-parameter constructor and caller-owned initializer are derived");
    // out-param: scalar return + T** parameter
    SignatureInventory op;
    op.typedefs = {{"THandle", "struct T *"}};
    op.functions = {{"createT", "int", {"THandle *"}}};       // THandle* = struct T ** (out-param)
    ConstructorIndex ixt = KnowledgeExtractor::extract(op);
    const ConstructorInfo* t = ixt.by_object_type("THandle");
    REQUIRE(t != nullptr);
    CHECK(t->constructor == "createT");

    // caller-owned: no function returns it; an Init function initialises it in place
    SignatureInventory li;
    li.typedefs = {{"L_t", "struct xL"}};
    li.functions = {{"initL", "void", {"L_t *"}}};
    ConstructorIndex ixl = KnowledgeExtractor::extract(li);
    const ConstructorInfo* l = ixl.by_object_type("L_t");
    REQUIRE(l != nullptr);
    CHECK(l->constructor.empty());
    CHECK(l->initializer == "initL");
}

void test_ek1_hints_optional_and_family() {
    TEST("EK1: empty hints are valid; hints supply only family + preferred variant");
    SignatureInventory inv;
    inv.typedefs = {{"QHandle", "struct QDef *"}};
    inv.functions = {{"xQueueGenericCreate", "QHandle", {"int","int","int"}},
                     {"xQueueCreateMutex",   "QHandle", {"int"}}};   // fewer params -> default pick
    ConstructorIndex none = KnowledgeExtractor::extract(inv);        // empty hints valid
    const ConstructorInfo* q = none.by_object_type("QHandle");
    REQUIRE(q != nullptr);
    CHECK(q->family == ObjectFamily::Unknown);          // family not derivable
    CHECK(q->constructor == "xQueueCreateMutex");       // structural default = fewest params

    KnowledgeHints h;
    h.families = {{"QDef", ObjectFamily::Queue}};
    h.preferred_ctor = {{"QDef", "xQueueGenericCreate"}};
    ConstructorIndex hinted = KnowledgeExtractor::extract(inv, h);
    const ConstructorInfo* q2 = hinted.by_object_type("QHandle");
    REQUIRE(q2 != nullptr);
    CHECK(q2->family == ObjectFamily::Queue);           // hint supplies the label
    CHECK(q2->constructor == "xQueueGenericCreate");    // hint overrides the variant
}

// The extracted index is consumed by the UNCHANGED EM2b ConstructorResolver over the SAME corpus.
void test_ek1_corpus_vs_baseline() {
    TEST("EK1: (optional) extracted index over the EM2b corpus vs the curated baseline");
    const char* fp = std::getenv("EK1_FUNCTIONS");
    const char* tp = std::getenv("EK1_TYPEDEFS");
    const char* cp = std::getenv("CDI_EM2B_CORPUS");
    if (!fp || !tp || !cp) { CHECK(true); return; }
    std::ifstream ff(fp), tf(tp), cf(cp);
    if (!ff || !tf || !cf) { CHECK(true); return; }

    SignatureInventory inv;
    std::string line;
    while (std::getline(tf, line)) { auto p = split(line, '\t'); if (p.size() >= 2) inv.typedefs.push_back({p[0], p[1]}); }
    while (std::getline(ff, line)) {
        auto p = split(line, '\t'); if (p.empty()) continue;
        ExtractorFunction f; f.name = p[0]; f.return_type = (p.size() > 1 ? p[1] : "");
        if (p.size() > 2) f.param_types = split(p[2], ';');
        inv.functions.push_back(std::move(f));
    }
    // Derive the index (hints supply only family labels + one preferred variant).
    ConstructorIndex extracted = KnowledgeExtractor::extract(inv, freertos_hints());
    ConstructorResolver r(extracted);

    int cuts = 0, examined = 0, resolved = 0, ambiguous = 0, unknown = 0, unsupported = 0, fully = 0;
    while (std::getline(cf, line)) {
        if (line.empty()) continue;
        auto tab = line.find('\t');
        std::string cut = line.substr(0, tab);
        std::string types = (tab == std::string::npos) ? "" : line.substr(tab + 1);
        std::vector<ConstructorResolver::Binding> params; int i = 0;
        for (auto& ty : split(types, ';')) if (!ty.empty()) params.push_back({"p" + std::to_string(i++), ty});
        CutResolution res = r.resolve(cut, params);
        ++cuts; examined += (int)res.objects.size();
        resolved += res.resolved; ambiguous += res.ambiguous;
        unknown += res.unknown;   unsupported += res.unsupported;
        if (res.fully_resolved()) ++fully;
    }
    std::printf("  EK1_EXTRACTED cuts=%d fully_resolved=%d | examined=%d resolved=%d "
                "ambiguous=%d unknown=%d unsupported=%d\n",
                cuts, fully, examined, resolved, ambiguous, unknown, unsupported);
    std::printf("  EK1_BASELINE  (curated)               | examined=211 resolved=90 "
                "ambiguous=0 unknown=41 unsupported=80\n");
    CHECK(cuts > 0);
    CHECK(ambiguous == 0);       // must stay zero
    CHECK(unknown < 41);         // must reduce Unknown vs the curated baseline
    CHECK(resolved > 90);        // and resolve more objects
}

}  // namespace

void run_ek1_tests() {
    test_ek1_structural_rules();
    test_ek1_outparam_and_initializer();
    test_ek1_hints_optional_and_family();
    test_ek1_corpus_vs_baseline();
}
