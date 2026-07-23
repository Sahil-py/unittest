#include "core/arena.h"

#include <cassert>
#include <cstring>

namespace cdi::core {

namespace {

// Round `n` up to the next multiple of `align` (a power of two).
//
// Written branchlessly, because this is on the hot path of every single allocation -
// which is to say, millions of times per translation unit.
[[nodiscard]] constexpr std::size_t align_up(std::size_t n, std::size_t align) noexcept {
    return (n + align - 1) & ~(align - 1);
}

[[nodiscard]] constexpr bool is_power_of_two(std::size_t v) noexcept {
    return v != 0 && (v & (v - 1)) == 0;
}

}  // namespace

Arena::Arena(std::size_t first_chunk_size)
    : next_chunk_size_(first_chunk_size == 0 ? kDefaultChunkSize : first_chunk_size) {}

Arena::~Arena() = default;

Arena::Arena(Arena&& other) noexcept
    : chunks_(std::move(other.chunks_)),
      next_chunk_size_(other.next_chunk_size_),
      bytes_used_(other.bytes_used_),
      bytes_reserved_(other.bytes_reserved_) {
    other.next_chunk_size_ = kDefaultChunkSize;
    other.bytes_used_      = 0;
    other.bytes_reserved_  = 0;
}

Arena& Arena::operator=(Arena&& other) noexcept {
    if (this != &other) {
        chunks_          = std::move(other.chunks_);
        next_chunk_size_ = other.next_chunk_size_;
        bytes_used_      = other.bytes_used_;
        bytes_reserved_  = other.bytes_reserved_;

        other.next_chunk_size_ = kDefaultChunkSize;
        other.bytes_used_      = 0;
        other.bytes_reserved_  = 0;
    }
    return *this;
}

bool Arena::add_chunk(std::size_t min_bytes) noexcept {
    // Geometric growth, capped. A single allocation larger than the cap gets its own
    // exactly-sized chunk rather than forcing the whole arena's chunk size upward -
    // otherwise one 5 MB string would make every subsequent chunk 5 MB.
    std::size_t size = next_chunk_size_;
    if (size < min_bytes) {
        size = min_bytes;
    }

    // new(nothrow): allocation failure is a Status, not an exception. Every caller is
    // already error-checking, and an exception here would be the one place the engine
    // could throw from a path that claims noexcept.
    auto* raw = new (std::nothrow) std::byte[size];
    if (raw == nullptr) {
        return false;
    }

    Chunk c;
    c.data = std::unique_ptr<std::byte[]>(raw);
    c.size = size;
    c.used = 0;
    chunks_.push_back(std::move(c));

    bytes_reserved_ += size;

    // Grow the NEXT chunk, but only up to the cap, and only from the standard size -
    // a one-off huge allocation must not permanently inflate the growth curve.
    if (next_chunk_size_ < kMaxChunkSize) {
        next_chunk_size_ = (next_chunk_size_ * 2 > kMaxChunkSize) ? kMaxChunkSize
                                                                  : next_chunk_size_ * 2;
    }
    return true;
}

void* Arena::allocate(std::size_t bytes, std::size_t align) noexcept {
    assert(is_power_of_two(align) && "alignment must be a power of two");

    if (bytes == 0) {
        // A zero-size allocation returns a valid, non-null, uniquely-usable pointer -
        // matching malloc(0) semantics closely enough that callers need not special-case.
        bytes = 1;
    }

    // Try the newest chunk first. In the overwhelmingly common case this is the only
    // chunk we ever look at, and the whole allocation is: align, compare, bump.
    if (!chunks_.empty()) {
        Chunk& c = chunks_.back();
        const std::size_t offset = align_up(c.used, align);

        // The `offset >= c.used` guard catches arithmetic overflow in align_up on an
        // absurd alignment. Cheap, and the alternative is a silent wrap.
        if (offset >= c.used && offset + bytes <= c.size) {
            std::byte* p = c.data.get() + offset;
            c.used       = offset + bytes;
            bytes_used_ += bytes;
            return p;
        }
    }

    // Need a new chunk. Size it to fit this allocation even if it is enormous.
    if (!add_chunk(bytes + align)) {
        return nullptr;   // out of memory - reported, never thrown
    }

    Chunk& c = chunks_.back();
    const std::size_t offset = align_up(c.used, align);
    if (offset + bytes > c.size) {
        return nullptr;   // should be impossible; refuse rather than corrupt
    }

    std::byte* p = c.data.get() + offset;
    c.used       = offset + bytes;
    bytes_used_ += bytes;
    return p;
}

std::string_view Arena::copy_string(std::string_view s) noexcept {
    // +1 for a NUL terminator, so the result can be handed to a C API without another
    // copy. The returned view's size() excludes it.
    void* p = allocate(s.size() + 1, alignof(char));
    if (p == nullptr) {
        return {};
    }

    auto* dst = static_cast<char*>(p);
    if (!s.empty()) {
        std::memcpy(dst, s.data(), s.size());
    }
    dst[s.size()] = '\0';

    return std::string_view(dst, s.size());
}

void Arena::reset() noexcept {
    chunks_.clear();
    next_chunk_size_ = kDefaultChunkSize;
    bytes_used_      = 0;
    bytes_reserved_  = 0;
}

void Arena::reset_keep_memory() noexcept {
    // Keep the chunks; just rewind the bump pointers.
    //
    // For a worker thread recycling one arena per TU, this avoids re-faulting pages the
    // OS has already handed us - which is a surprisingly large fraction of the cost of
    // parsing many small files.
    for (Chunk& c : chunks_) {
        c.used = 0;
    }
    bytes_used_ = 0;
    // bytes_reserved_ is unchanged: we still hold the memory.
}

}  // namespace cdi::core
