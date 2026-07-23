// core/json.h - a minimal, dependency-free JSON value + writer + parser.
//
// PURPOSE
//   Shared JSON infrastructure for the engine AND the product layer. Deliberately small:
//   objects, arrays, strings, numbers, bool, null. No external library (the engine inlines
//   its dependencies).
//
// HISTORY
//   Relocated from testmodel/json.h to Core in P0 Stage 0. It was always Core-grade
//   infrastructure (no TestModel dependency); moving it here lets the Product layer reuse it
//   WITHOUT depending on an engine module, keeping the Product<->Engine boundary intact.
//   `testmodel/json.h` remains as a forwarding shim so existing TestModel code is unchanged.
//
// THREAD SAFETY  Value type; immutable once built for reading.

#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace cdi::core::json {

enum class Type : std::uint8_t { Null, Bool, Number, String, Array, Object };

class Value {
public:
    Value() = default;
    static Value make_object() { Value v; v.type_ = Type::Object; return v; }
    static Value make_array()  { Value v; v.type_ = Type::Array;  return v; }
    static Value of(bool b)        { Value v; v.type_ = Type::Bool; v.bool_ = b; return v; }
    static Value of(double n)      { Value v; v.type_ = Type::Number; v.num_ = n; return v; }
    static Value of(long long n)   { return of(static_cast<double>(n)); }
    static Value of(int n)         { return of(static_cast<double>(n)); }
    static Value of(std::string s) { Value v; v.type_ = Type::String; v.str_ = std::move(s); return v; }
    static Value of(const char* s) { return of(std::string(s)); }

    [[nodiscard]] Type type() const noexcept { return type_; }
    [[nodiscard]] bool is_object() const noexcept { return type_ == Type::Object; }
    [[nodiscard]] bool is_array()  const noexcept { return type_ == Type::Array; }

    // Object building/access (ordered, for deterministic output).
    void set(std::string key, Value v) { members_.emplace_back(std::move(key), std::move(v)); }
    [[nodiscard]] const Value* find(std::string_view key) const {
        for (const auto& m : members_) if (m.first == key) return &m.second;
        return nullptr;
    }
    // Object members in insertion order - the symmetric counterpart to elems() for arrays. Lets a
    // caller enumerate a parsed object (e.g. to round-trip unknown keys it does not otherwise read).
    [[nodiscard]] const std::vector<std::pair<std::string, Value>>& members() const noexcept { return members_; }
    // Array building/access.
    void push(Value v) { elems_.push_back(std::move(v)); }
    [[nodiscard]] const std::vector<Value>& elems() const noexcept { return elems_; }

    // Typed reads with defaults (tolerant - a missing/wrong-typed field yields the default).
    [[nodiscard]] bool        as_bool(bool d = false) const { return type_ == Type::Bool ? bool_ : d; }
    [[nodiscard]] double      as_num(double d = 0) const { return type_ == Type::Number ? num_ : d; }
    [[nodiscard]] long long   as_int(long long d = 0) const { return type_ == Type::Number ? static_cast<long long>(num_) : d; }
    [[nodiscard]] std::string as_str(std::string d = {}) const { return type_ == Type::String ? str_ : std::move(d); }

    [[nodiscard]] long long   int_at(std::string_view k, long long d = 0) const {
        const Value* v = find(k); return v ? v->as_int(d) : d; }
    [[nodiscard]] std::string str_at(std::string_view k, std::string d = {}) const {
        const Value* v = find(k); return v ? v->as_str(std::move(d)) : std::move(d); }
    [[nodiscard]] bool        bool_at(std::string_view k, bool d = false) const {
        const Value* v = find(k); return v ? v->as_bool(d) : d; }

    // Serialise to a JSON string (compact, deterministic member order).
    [[nodiscard]] std::string dump(int indent = 2) const;

private:
    friend Value parse(std::string_view text, std::string& error);
    void dump_to(std::string& out, int indent, int depth) const;

    Type   type_ = Type::Null;
    bool   bool_ = false;
    double num_  = 0;
    std::string str_;
    std::vector<Value> elems_;
    std::vector<std::pair<std::string, Value>> members_;
};

// Parse JSON. On error, returns a Null value and sets `error`.
[[nodiscard]] Value parse(std::string_view text, std::string& error);

}  // namespace cdi::core::json
