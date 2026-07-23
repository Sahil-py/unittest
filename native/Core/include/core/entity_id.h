// Core/entity_id.h - stable, deterministic entity identity.
//
// ===========================================================================
// THE TWO-LEVEL IDENTITY DESIGN - the most important thing in this header
//
// The IDM defines EntityId as a STRING:  "fn:src/util.c/checksum#a1b2c3"
//
// That form is essential at the boundary (it is stable across runs, human-readable,
// diffable, and it is what C# and the database use). But it would be ruinous on the hot
// path: the lexer would allocate and hash a string for every token span, and we would
// never see 10 MB/s/core.
//
// So identity exists at TWO levels, and the split is deliberate:
//
//   INTERNAL (hot path)   compact indices - FileId, and the 64-bit `hash` below.
//                         Comparison is one integer compare. No allocation, ever.
//
//   BOUNDARY (lowering)   the canonical STRING, composed on demand by to_string().
//                         Allocates - and that is fine, because it happens once per
//                         entity at serialization, not once per token.
//
// EntityId carries both: it is a (kind, hash64) pair that can RENDER its canonical
// string when asked. Cheap to pass around, exact when it matters.
// ===========================================================================
//
//
// DETERMINISM (invariant D1)
//
// The hash is derived from CONTENT (kind + scope + name + signature) using the versioned
// hasher in core/hash.h. Never from a pointer, never from an allocation order, never
// from a counter.
//
// Consequence: re-importing unchanged source produces IDENTICAL ids. That is what makes
// incremental diffing, cross-revision comparison, and content-addressed caching possible
// at all. An id derived from a counter would change the moment a file was parsed in a
// different order.
//
// AR-14: the hash ALGORITHM is versioned (see hash.h). Changing it re-keys every id in
// every stored project - so the version bump makes that breaking change visible, rather
// than letting it happen silently.

#pragma once

#include "core/hash.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace cdi::core {

// What an id names. The prefix in the canonical string form.
//
// APPEND-ONLY. Never renumber, never remove: these values are baked into the hash (so a
// renumber would re-key everything) and into persisted ids.
enum class EntityKind : std::uint8_t {
    Unknown = 0,
    File,
    TranslationUnit,
    Symbol,
    Function,
    Variable,
    Parameter,
    Type,
    Struct,
    Union,
    Enum,
    Typedef,
    Macro,
    Statement,
    Expression,
    CallSite,
    Reference,
    Diagnostic,
    Include,
    Dependency,
};

// The canonical short prefix used in the string form ("fn", "struct", "diag", ...).
// Matches the IDM exactly - these strings are persisted, so they are frozen.
[[nodiscard]] std::string_view prefix_of(EntityKind kind) noexcept;

class EntityId {
public:
    constexpr EntityId() noexcept = default;

    // --- Construction. All deterministic, all content-derived. ---

    // The general form: kind + scope + name (+ optional signature to disambiguate
    // overloads / redeclarations).
    //
    // The signature is what makes two same-named functions with different parameters
    // distinct ids - and it is why the IDM's id scheme has a `#hash` suffix at all.
    [[nodiscard]] static EntityId make(EntityKind kind,
                                       std::string_view scope,
                                       std::string_view name,
                                       std::string_view signature = {}) noexcept;

    // For entities identified purely by content (a Diagnostic, an interned Type).
    // The caller has already computed a content hash; we just tag it with a kind.
    [[nodiscard]] static EntityId from_hash(EntityKind kind, std::uint64_t content_hash) noexcept;

    // --- Cheap accessors. No allocation. ---

    [[nodiscard]] constexpr EntityKind    kind() const noexcept { return kind_; }
    [[nodiscard]] constexpr std::uint64_t hash() const noexcept { return hash_; }
    [[nodiscard]] constexpr bool          valid() const noexcept {
        return kind_ != EntityKind::Unknown;
    }

    // --- The canonical string form. ALLOCATES. Use at the boundary, not in a loop. ---
    //
    // Produces e.g.  "fn:src/util.c/checksum#a1b2c3d4"
    //
    // Deterministic: the same entity always renders the same string, on every machine,
    // in every locale (the hex digits are produced by hand, never by a locale-aware
    // formatter - std::to_string and printf can both be locale-sensitive).
    [[nodiscard]] std::string to_string() const;

    // Equality and ordering are on (kind, hash) - one integer compare each.
    //
    // Collision risk: 64 bits over, say, 10^7 entities gives a birthday collision
    // probability around 10^-6. We accept that, and it is why `scope` and `signature`
    // are folded in - a collision requires two DIFFERENT entities to hash identically,
    // not merely two same-named ones.
    friend constexpr bool operator==(const EntityId& a, const EntityId& b) noexcept {
        return a.kind_ == b.kind_ && a.hash_ == b.hash_;
    }
    friend constexpr bool operator!=(const EntityId& a, const EntityId& b) noexcept {
        return !(a == b);
    }

    // Total order, for deterministic sorting. NEVER sort entities by pointer.
    friend constexpr bool operator<(const EntityId& a, const EntityId& b) noexcept {
        if (a.kind_ != b.kind_) {
            return static_cast<std::uint8_t>(a.kind_) < static_cast<std::uint8_t>(b.kind_);
        }
        return a.hash_ < b.hash_;
    }

private:
    constexpr EntityId(EntityKind kind, std::uint64_t hash) noexcept
        : hash_(hash), kind_(kind) {}

    // The canonical string is NOT stored. Storing it would put a std::string in every
    // entity reference - millions of allocations, for a string almost nobody reads.
    // It is composed on demand, from these two fields, which is why they must be
    // sufficient to reproduce it.
    std::uint64_t hash_ = 0;
    EntityKind    kind_ = EntityKind::Unknown;

    // Rendered form needs the original text, which we do not keep. So to_string() emits
    // the STABLE, HASH-BASED canonical form: "<prefix>:<hash-hex>". Callers that want the
    // full human-readable "fn:scope/name#hash" pass the scope/name back in via
    // to_string_full() below - typically at lowering, where they have them anyway.
public:
    // The full IDM form, when the caller still has the source text to hand.
    // e.g. to_string_full("src/util.c", "checksum") -> "fn:src/util.c/checksum#a1b2c3d4"
    [[nodiscard]] std::string to_string_full(std::string_view scope,
                                             std::string_view name) const;
};

// Hash support, so EntityId can be a key in an unordered container.
//
// NOTE: if you iterate such a container and let the ORDER reach any output, you have
// created a determinism bug (D1). Sort first. Always.
struct EntityIdHasher {
    [[nodiscard]] std::size_t operator()(const EntityId& id) const noexcept {
        return static_cast<std::size_t>(id.hash());
    }
};

}  // namespace cdi::core
