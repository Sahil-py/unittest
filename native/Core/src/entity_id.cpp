#include "core/entity_id.h"

namespace cdi::core {

std::string_view prefix_of(EntityKind kind) noexcept {
    // These strings are PERSISTED (they appear in every stored id), so they are frozen.
    // Changing one re-keys every id of that kind. They match the IDM exactly.
    switch (kind) {
        case EntityKind::Unknown:         return "unknown";
        case EntityKind::File:            return "file";
        case EntityKind::TranslationUnit: return "tu";
        case EntityKind::Symbol:          return "sym";
        case EntityKind::Function:        return "fn";
        case EntityKind::Variable:        return "var";
        case EntityKind::Parameter:       return "param";
        case EntityKind::Type:            return "type";
        case EntityKind::Struct:          return "struct";
        case EntityKind::Union:           return "union";
        case EntityKind::Enum:            return "enum";
        case EntityKind::Typedef:         return "typedef";
        case EntityKind::Macro:           return "macro";
        case EntityKind::Statement:       return "stmt";
        case EntityKind::Expression:      return "expr";
        case EntityKind::CallSite:        return "call";
        case EntityKind::Reference:       return "ref";
        case EntityKind::Diagnostic:      return "diag";
        case EntityKind::Include:         return "inc";
        case EntityKind::Dependency:      return "dep";
    }
    return "unknown";
}

EntityId EntityId::make(EntityKind kind,
                        std::string_view scope,
                        std::string_view name,
                        std::string_view signature) noexcept {
    // Hashed FIELD BY FIELD, each length-prefixed (write_string does this).
    //
    // The length prefix is what prevents the classic ambiguity:
    //   scope="ab", name="c"   vs   scope="a", name="bc"
    // Without it these produce identical hashes, and two DIFFERENT entities collapse to
    // one id - which would silently merge two functions in the model.
    Hasher h;
    h.write_enum(kind);
    h.write_string(scope);
    h.write_string(name);
    h.write_string(signature);

    return EntityId(kind, h.finish());
}

EntityId EntityId::from_hash(EntityKind kind, std::uint64_t content_hash) noexcept {
    // Fold the kind in, so a Diagnostic and a Type with coincidentally equal content
    // hashes cannot compare equal.
    Hasher h;
    h.write_enum(kind);
    h.write_u64(content_hash);
    return EntityId(kind, h.finish());
}

namespace {

// Hex, by hand, lowercase, fixed 16 digits.
//
// Deliberately NOT printf("%016llx") or std::format: printf is locale-sensitive in ways
// that have historically surprised people, and we cannot afford ANY locale dependency in
// something that gets persisted and compared byte-for-byte across machines (D1).
//
// Sixteen digits, always - no truncation. A shortened hash means a higher collision rate,
// and an id collision silently merges two entities.
void append_hex64(std::string& out, std::uint64_t v) {
    static constexpr char kDigits[] = "0123456789abcdef";
    char buf[16];
    for (int i = 15; i >= 0; --i) {
        buf[i] = kDigits[v & 0xFu];
        v >>= 4;
    }
    out.append(buf, 16);
}

}  // namespace

std::string EntityId::to_string() const {
    // The compact canonical form: "<prefix>:<hash-hex>"
    //
    // Used when the caller no longer has the original scope/name text - which is the
    // common case once an id has been passed around. It is fully stable and fully
    // comparable; it is simply less readable than the full form.
    const std::string_view p = prefix_of(kind_);

    std::string out;
    out.reserve(p.size() + 1 + 16);
    out.append(p);
    out.push_back(':');
    append_hex64(out, hash_);
    return out;
}

std::string EntityId::to_string_full(std::string_view scope, std::string_view name) const {
    // The full IDM form: "fn:src/util.c/checksum#a1b2c3d4e5f60718"
    //
    // This is what gets persisted and shown to humans. The caller supplies the scope and
    // name because we deliberately do not store them (see the header: storing them would
    // put a std::string in every entity reference).
    const std::string_view p = prefix_of(kind_);

    std::string out;
    out.reserve(p.size() + scope.size() + name.size() + 20);
    out.append(p);
    out.push_back(':');
    out.append(scope);
    if (!scope.empty() && !name.empty()) {
        out.push_back('/');
    }
    out.append(name);
    out.push_back('#');
    append_hex64(out, hash_);
    return out;
}

}  // namespace cdi::core
