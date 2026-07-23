#include "profile/type_desc.h"

#include <cstring>

namespace cdi::profile {

const TypeDesc* make_primitive(core::Arena& a, PrimitiveClass cls,
                               std::uint32_t size, std::uint32_t align,
                               bool is_signed) noexcept {
    auto* t = a.create<TypeDesc>();
    if (t == nullptr) return nullptr;
    t->kind       = TypeKind::Primitive;
    t->prim_class = cls;
    t->prim_size  = size;
    t->prim_align = align;
    t->is_signed  = is_signed;
    return t;
}

const TypeDesc* make_pointer(core::Arena& a, std::uint32_t ptr_size,
                             std::uint32_t ptr_align, const TypeDesc* pointee) noexcept {
    auto* t = a.create<TypeDesc>();
    if (t == nullptr) return nullptr;
    t->kind       = TypeKind::Pointer;
    t->prim_size  = ptr_size;    // a pointer's own size/align live in the primitive slots,
    t->prim_align = ptr_align;   // so the layout engine treats it uniformly as a scalar leaf
    t->pointee    = pointee;
    return t;
}

const TypeDesc* make_array(core::Arena& a, const TypeDesc* element,
                           std::uint64_t count) noexcept {
    auto* t = a.create<TypeDesc>();
    if (t == nullptr) return nullptr;
    t->kind        = TypeKind::Array;
    t->pointee     = element;   // reuse `pointee` as the element pointer
    t->array_count = count;
    return t;
}

namespace {

// Copy a member span into the arena so the returned TypeDesc owns it (the caller's span
// is usually a temporary initializer_list-backed array).
std::span<const MemberDesc> copy_members(core::Arena& a,
                                         std::span<const MemberDesc> members) noexcept {
    if (members.empty()) return {};
    std::span<MemberDesc> dst = a.allocate_array<MemberDesc>(members.size());
    if (dst.empty()) return {};
    for (std::size_t i = 0; i < members.size(); ++i) {
        dst[i] = members[i];
        // Intern the member name so it outlives the caller's temporary.
        dst[i].name = a.copy_string(members[i].name);
    }
    return std::span<const MemberDesc>(dst.data(), dst.size());
}

}  // namespace

const TypeDesc* make_struct(core::Arena& a, std::span<const MemberDesc> members,
                            RecordAttr attrs, std::uint32_t explicit_align) noexcept {
    auto* t = a.create<TypeDesc>();
    if (t == nullptr) return nullptr;
    t->kind           = TypeKind::Struct;
    t->members        = copy_members(a, members);
    t->record_attrs   = attrs;
    t->explicit_align = explicit_align;
    return t;
}

const TypeDesc* make_union(core::Arena& a, std::span<const MemberDesc> members,
                           RecordAttr attrs, std::uint32_t explicit_align) noexcept {
    auto* t = a.create<TypeDesc>();
    if (t == nullptr) return nullptr;
    t->kind           = TypeKind::Union;
    t->members        = copy_members(a, members);
    t->record_attrs   = attrs;
    t->explicit_align = explicit_align;
    return t;
}

const TypeDesc* make_enum(core::Arena& a, const TypeDesc* underlying) noexcept {
    auto* t = a.create<TypeDesc>();
    if (t == nullptr) return nullptr;
    t->kind            = TypeKind::Enum;
    t->enum_underlying = underlying;
    return t;
}

}  // namespace cdi::profile
