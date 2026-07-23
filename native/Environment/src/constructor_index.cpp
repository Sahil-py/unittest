#include "environment/constructor_index.h"

namespace cdi::environment {

const char* to_string(ApiRole r) noexcept {
    switch (r) {
        case ApiRole::Constructor:   return "constructor";
        case ApiRole::Destructor:    return "destructor";
        case ApiRole::Initializer:   return "initializer";
        case ApiRole::Reset:         return "reset";
        case ApiRole::Operation:     return "operation";
        case ApiRole::Configuration: return "configuration";
        case ApiRole::Unknown:       break;
    }
    return "unknown";
}

const char* to_string(ObjectFamily f) noexcept {
    switch (f) {
        case ObjectFamily::Queue:        return "Queue";
        case ObjectFamily::Task:         return "Task";
        case ObjectFamily::Timer:        return "Timer";
        case ObjectFamily::Semaphore:    return "Semaphore";
        case ObjectFamily::List:         return "List";
        case ObjectFamily::StreamBuffer: return "StreamBuffer";
        case ObjectFamily::EventGroup:   return "EventGroup";
        case ObjectFamily::Unknown:      break;
    }
    return "Unknown";
}

void ConstructorIndex::register_type(ConstructorInfo info) {
    for (auto& e : infos_)                       // last registration for a type wins (idempotent update)
        if (e.object_type == info.object_type) { e = std::move(info); return; }
    infos_.push_back(std::move(info));
}

const ConstructorInfo* ConstructorIndex::by_object_type(std::string_view type) const {
    for (const auto& e : infos_) if (e.object_type == type) return &e;
    return nullptr;
}
const ConstructorInfo* ConstructorIndex::by_constructor(std::string_view fn) const {
    for (const auto& e : infos_) if (e.constructor == fn && !e.constructor.empty()) return &e;
    return nullptr;
}
const ConstructorInfo* ConstructorIndex::by_destructor(std::string_view fn) const {
    for (const auto& e : infos_) if (e.destructor == fn && !e.destructor.empty()) return &e;
    return nullptr;
}
const ConstructorInfo* ConstructorIndex::by_initializer(std::string_view fn) const {
    for (const auto& e : infos_) if (e.initializer == fn && !e.initializer.empty()) return &e;
    return nullptr;
}
const ConstructorInfo* ConstructorIndex::by_reset(std::string_view fn) const {
    for (const auto& e : infos_) if (e.reset == fn && !e.reset.empty()) return &e;
    return nullptr;
}

ApiRole ConstructorIndex::role_of(std::string_view fn) const {
    for (const auto& e : infos_) {
        if (!e.constructor.empty() && e.constructor == fn) return ApiRole::Constructor;
        if (!e.destructor.empty()  && e.destructor  == fn) return ApiRole::Destructor;
        if (!e.initializer.empty() && e.initializer == fn) return ApiRole::Initializer;
        if (!e.reset.empty()       && e.reset       == fn) return ApiRole::Reset;
        for (const auto& op : e.operations)     if (op == fn) return ApiRole::Operation;
        for (const auto& cf : e.configurations) if (cf == fn) return ApiRole::Configuration;
    }
    return ApiRole::Unknown;
}

Lifecycle ConstructorIndex::lifecycle(std::string_view type) const {
    Lifecycle lc;
    const ConstructorInfo* info = by_object_type(type);
    if (!info) return lc;
    lc.object_type = info->object_type;
    lc.family = info->family;
    // construct or (for caller-owned storage) initialise
    if (info->has_constructor())      lc.stages.push_back({ApiRole::Constructor, info->constructor});
    else if (info->has_initializer()) lc.stages.push_back({ApiRole::Initializer, info->initializer});
    lc.stages.push_back({ApiRole::Operation, ""});   // the CUT slots in here
    if (info->has_destructor())       lc.stages.push_back({ApiRole::Destructor, info->destructor});
    return lc;
}

std::vector<std::string> ConstructorIndex::object_types() const {
    std::vector<std::string> t; t.reserve(infos_.size());
    for (const auto& e : infos_) t.push_back(e.object_type);
    return t;
}

}  // namespace cdi::environment
