// Core/arena.h - bump allocator.
//
// WHY AN ARENA
//
// The frontend allocates millions of small, short-lived objects: tokens, AST nodes,
// interned strings. Every one of them lives exactly as long as the translation unit and
// dies with it. Using the general-purpose heap for that means:
//
//   - a malloc/free pair per node (each ~50-100ns, plus lock contention across threads)
//   - fragmentation
//   - a destructor walk over millions of objects at teardown, for no purpose
//
// An arena replaces all of that with a pointer bump on allocation, and a handful of
// free() calls at the end. It is typically 10-50x faster for this pattern, and it is
// what makes the >10 MB/s/core target reachable at all.
//
//
// ===========================================================================
// THE DETERMINISM WARNING - read this before using an arena pointer for anything
//
//   NEVER derive an id, a hash, a sort order, or ANY observable output from an
//   arena pointer's ADDRESS.
//
// Addresses depend on allocation order, chunk sizes, ASLR, and the OS. They differ
// between runs of the same program on the same input. Anything derived from them is
// nondeterministic by construction - and it will not fail consistently, which means it
// will be diagnosed as "a flaky test" for months.
//
// Use content hashes (core/hash.h) or explicit indices. Never pointers.
// ===========================================================================
//
//
// NO DESTRUCTORS
//
// Arena-allocated objects are NEVER destructed. That is the whole point - we free
// millions of nodes by dropping a few chunks, not by walking a destructor chain.
//
// So `create<T>()` static_asserts that T is trivially destructible. If you need an
// object with a destructor (a std::string, a std::vector), it does not belong in an
// arena - and the compiler will tell you so, at the point of the mistake, rather than
// leaking silently in production.

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace cdi::core {

class Arena {
public:
    // 64 KiB. Large enough that the per-chunk overhead is negligible, small enough that
    // a tiny TU does not commit a megabyte. Chunks grow geometrically from here.
    static constexpr std::size_t kDefaultChunkSize = 64 * 1024;

    // Growth is capped: without a cap, a 500 MB TU would eventually request a single
    // 256 MB chunk, and a failed allocation of that size is far more likely (and far
    // more wasteful) than several smaller ones.
    static constexpr std::size_t kMaxChunkSize = 4 * 1024 * 1024;

    explicit Arena(std::size_t first_chunk_size = kDefaultChunkSize);
    ~Arena();

    // Non-copyable: an arena owns memory that pointers elsewhere refer to. Copying it
    // would silently produce dangling pointers into the original.
    Arena(const Arena&)            = delete;
    Arena& operator=(const Arena&) = delete;

    Arena(Arena&&) noexcept;
    Arena& operator=(Arena&&) noexcept;

    // Raw allocation. `align` must be a power of two.
    // Returns nullptr on allocation failure - it does NOT throw, because every caller is
    // already returning Result<T> and an exception here would be the one place the engine
    // could throw unexpectedly.
    [[nodiscard]] void* allocate(std::size_t bytes, std::size_t align) noexcept;

    // Construct a T in the arena.
    //
    // T MUST be trivially destructible - the arena never runs destructors. This is
    // enforced at compile time, so the mistake is impossible rather than merely
    // discouraged.
    template <typename T, typename... Args>
    [[nodiscard]] T* create(Args&&... args) noexcept {
        static_assert(std::is_trivially_destructible_v<T>,
                      "Arena never runs destructors. A type needing one does not belong "
                      "in an arena - use the heap, or restructure it as POD.");
        void* p = allocate(sizeof(T), alignof(T));
        if (p == nullptr) return nullptr;
        return new (p) T(std::forward<Args>(args)...);
    }

    // An uninitialised array. Caller fills it.
    template <typename T>
    [[nodiscard]] std::span<T> allocate_array(std::size_t count) noexcept {
        static_assert(std::is_trivially_destructible_v<T>,
                      "Arena never runs destructors.");
        if (count == 0) return {};

        // Overflow check. Without it, a corrupt/hostile count could wrap and produce a
        // tiny allocation that the caller then writes gigabytes into.
        if (count > (SIZE_MAX / sizeof(T))) return {};

        void* p = allocate(sizeof(T) * count, alignof(T));
        if (p == nullptr) return {};
        return std::span<T>(static_cast<T*>(p), count);
    }

    // Copy a string into the arena. NUL-terminated (so it can be handed to C APIs)
    // but the returned view's size() excludes the NUL.
    //
    // This is how the lexer interns identifiers without a std::string allocation each.
    [[nodiscard]] std::string_view copy_string(std::string_view s) noexcept;

    // Drop all memory and start over. Chunks are FREED, not retained.
    void reset() noexcept;

    // Keep the chunks, reset the bump pointers. Faster than reset() when the arena is
    // reused (e.g. one arena per worker thread, recycled per TU) - it avoids re-faulting
    // pages that were already touched.
    void reset_keep_memory() noexcept;

    // --- Stats. For diagnostics and for proving we are not leaking. ---
    [[nodiscard]] std::size_t bytes_used() const noexcept { return bytes_used_; }
    [[nodiscard]] std::size_t bytes_reserved() const noexcept { return bytes_reserved_; }
    [[nodiscard]] std::size_t chunk_count() const noexcept { return chunks_.size(); }

private:
    struct Chunk {
        std::unique_ptr<std::byte[]> data;
        std::size_t                  size = 0;
        std::size_t                  used = 0;
    };

    [[nodiscard]] bool add_chunk(std::size_t min_bytes) noexcept;

    std::vector<Chunk> chunks_;
    std::size_t        next_chunk_size_ = kDefaultChunkSize;
    std::size_t        bytes_used_      = 0;
    std::size_t        bytes_reserved_  = 0;
};

}  // namespace cdi::core
