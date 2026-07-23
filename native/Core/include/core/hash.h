// Core/hash.h - deterministic hashing.
//
// ===========================================================================
// THIS HEADER IS LOAD-BEARING FOR DETERMINISM (invariant D1).
//
// Content hashes are how we get: stable EntityIds, diagnostic dedup keys, the
// content-addressed build cache, and reproducible artifacts. If hashing is not
// bit-for-bit reproducible across runs, machines, and OSes, ALL of that quietly breaks -
// and the symptom will be a flaky test that nobody can reproduce.
// ===========================================================================
//
//
// TWO RULES, AND THEY ARE NOT NEGOTIABLE
// --------------------------------------
//
// RULE 1: NEVER HASH RAW STRUCT BYTES.
//
//     Hasher h;
//     h.write(&my_struct, sizeof(my_struct));   // <-- CATASTROPHIC
//
//   A struct with alignment padding contains UNINITIALISED BYTES between its fields.
//   Their contents are whatever was previously on the stack. Hashing them gives a
//   different result on every run.
//
//   This is the single nastiest determinism bug in C++. It does not fail consistently.
//   It fails one run in twenty, on one machine, and it can burn weeks.
//
//   Hash FIELDS, explicitly. Always. There is a helper below that makes it easy, and
//   there is deliberately NO overload that takes an arbitrary struct by value - the API
//   makes the wrong thing impossible rather than merely discouraged.
//
//
// RULE 2: THE ALGORITHM IS VERSIONED.
//
//   The hash algorithm is part of the ID CONTRACT. Entity ids embed a hash; the build
//   cache is keyed on one. If we ever change the algorithm - to fix a collision, to go
//   faster, to adopt a library - EVERY id changes and EVERY cached artifact is
//   invalidated. That is a de-facto breaking change.
//
//   In v1.0 this was an UNVERSIONED, implicit dependency (deferred risk AR-14). We are
//   fixing it here, for free, before anything depends on it: the version is explicit,
//   it is stamped into the seed, and changing the algorithm therefore REQUIRES bumping
//   the version - which makes the breaking change visible instead of silent.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace cdi::core {

// ---------------------------------------------------------------------------
// The hash algorithm version. Part of the ID contract. (AR-14)
//
// Bump this ONLY when the algorithm itself changes - and understand that doing so
// re-keys every stored id and invalidates every cached artifact. It is a MAJOR event,
// and it should feel like one.
// ---------------------------------------------------------------------------
inline constexpr std::uint32_t kHashAlgorithmVersion = 1;

// FNV-1a, 64-bit.
//
// Chosen for: determinism (no SIMD, no CPU-feature dispatch, no unaligned tricks that
// vary by platform), zero dependencies, and utter simplicity. It is not the fastest hash
// available, and that is a deliberate trade: at M2 we need CORRECT and REPRODUCIBLE far
// more than we need fast, and a faster hash can be swapped in behind this interface by
// bumping kHashAlgorithmVersion.
//
// Explicitly NOT std::hash: std::hash is permitted to differ between compilers, between
// standard-library versions, and even between runs (some implementations randomise seeds
// to resist HashDoS). Using it for anything persisted would be a determinism disaster.
class Hasher {
public:
    // The seed folds in the algorithm version, so a version bump changes every hash.
    // The change is therefore loud, not silent.
    constexpr Hasher() noexcept
        : state_(kFnvOffsetBasis) {
        write_u32(kHashAlgorithmVersion);
    }

    // Raw bytes. Safe for things that ARE just bytes (file contents, a UTF-8 string).
    // NOT safe for structs - see RULE 1.
    constexpr Hasher& write_bytes(const void* data, std::size_t len) noexcept {
        const auto* p = static_cast<const std::uint8_t*>(data);
        for (std::size_t i = 0; i < len; ++i) {
            state_ ^= static_cast<std::uint64_t>(p[i]);
            state_ *= kFnvPrime;
        }
        return *this;
    }

    // Integers are hashed LITTLE-ENDIAN EXPLICITLY, not by memcpy.
    //
    // Hashing an int's raw bytes would make the hash endian-dependent - fine today on
    // x64, wrong the day anyone builds for a big-endian target, and the resulting
    // corruption would look like anything except an endianness bug.
    constexpr Hasher& write_u8(std::uint8_t v) noexcept {
        state_ ^= static_cast<std::uint64_t>(v);
        state_ *= kFnvPrime;
        return *this;
    }

    constexpr Hasher& write_u32(std::uint32_t v) noexcept {
        write_u8(static_cast<std::uint8_t>(v & 0xFFu));
        write_u8(static_cast<std::uint8_t>((v >> 8) & 0xFFu));
        write_u8(static_cast<std::uint8_t>((v >> 16) & 0xFFu));
        write_u8(static_cast<std::uint8_t>((v >> 24) & 0xFFu));
        return *this;
    }

    constexpr Hasher& write_u64(std::uint64_t v) noexcept {
        write_u32(static_cast<std::uint32_t>(v & 0xFFFFFFFFu));
        write_u32(static_cast<std::uint32_t>(v >> 32));
        return *this;
    }

    constexpr Hasher& write_i32(std::int32_t v) noexcept {
        return write_u32(static_cast<std::uint32_t>(v));
    }

    // A string is hashed as (length, bytes). Including the length prevents the classic
    // collision where {"ab","c"} and {"a","bc"} hash identically - which would let two
    // different symbols collapse to one EntityId.
    constexpr Hasher& write_string(std::string_view s) noexcept {
        write_u64(static_cast<std::uint64_t>(s.size()));
        for (char c : s) {
            write_u8(static_cast<std::uint8_t>(c));
        }
        return *this;
    }

    // Enums: hashed by their underlying integer value, explicitly.
    template <typename E>
    constexpr Hasher& write_enum(E v) noexcept {
        return write_i32(static_cast<std::int32_t>(v));
    }

    [[nodiscard]] constexpr std::uint64_t finish() const noexcept { return state_; }

private:
    static constexpr std::uint64_t kFnvOffsetBasis = 14695981039346656037ull;
    static constexpr std::uint64_t kFnvPrime       = 1099511628211ull;

    std::uint64_t state_;
};

// Convenience: hash a string in one shot.
[[nodiscard]] constexpr std::uint64_t hash_string(std::string_view s) noexcept {
    return Hasher{}.write_string(s).finish();
}

// Combine two hashes deterministically and order-DEPENDENTLY.
//
// Order matters, and that is correct: hashing {a, b} must differ from {b, a}, or two
// different orderings of the same fields would collide.
//
// Where order should NOT matter (e.g. an unordered set), SORT FIRST and then combine.
// Never rely on container iteration order - std::unordered_map's order is unspecified
// and varies between runs. Letting it reach a hash is a determinism bug (D1).
[[nodiscard]] constexpr std::uint64_t hash_combine(std::uint64_t a, std::uint64_t b) noexcept {
    return Hasher{}.write_u64(a).write_u64(b).finish();
}

}  // namespace cdi::core
