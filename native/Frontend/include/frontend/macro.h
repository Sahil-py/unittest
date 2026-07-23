// frontend/macro.h - the macro table (C17 6.10.3).
//
// PURPOSE
//   Store #define'd macros and answer "is this identifier a macro, and what does it expand
//   to". Object-like and function-like, including variadic (`...` / __VA_ARGS__).
//
// DEPENDENCIES  frontend/token, Core (arena for owned token text). Compiler-independent:
//   the profile's predefined macros are seeded IN as ordinary MacroDefs; the table has no
//   TASKING knowledge of its own.
//
// THREAD SAFETY  Mutated during preprocessing (a single-threaded phase). One per session.

#pragma once

#include "frontend/token.h"

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace cdi::frontend {

struct MacroDef {
    std::string_view        name;
    bool                    function_like = false;
    bool                    variadic      = false;   // trailing `...`
    std::vector<std::string_view> params;            // parameter names (in order)
    std::vector<Token>      body;                     // replacement list (pp-tokens)

    // Where it was defined (diagnostics + __LINE__ base). Invalid for predefined.
    core::SourceSpan        span{};
    bool                    predefined = false;

    [[nodiscard]] bool has_param(std::string_view p, std::size_t& index) const noexcept {
        for (std::size_t i = 0; i < params.size(); ++i) {
            if (params[i] == p) { index = i; return true; }
        }
        return false;
    }
};

// Owns macro definitions and the strings backing predefined/synthesised macro text.
class MacroTable {
public:
    // Define (replacing any prior definition). The MacroDef's string_views must reference
    // storage that outlives the table (source buffers, or intern() below).
    void define(MacroDef def) { macros_[std::string(def.name)] = std::move(def); }

    void undef(std::string_view name) { macros_.erase(std::string(name)); }

    [[nodiscard]] const MacroDef* find(std::string_view name) const {
        auto it = macros_.find(std::string(name));
        return it == macros_.end() ? nullptr : &it->second;
    }

    [[nodiscard]] bool defined(std::string_view name) const {
        return macros_.count(std::string(name)) != 0;
    }

    [[nodiscard]] std::size_t size() const noexcept { return macros_.size(); }

    // Intern a string so a synthesised macro (predefined seed, or a name built at runtime)
    // has stable storage a string_view can point at for the table's lifetime.
    [[nodiscard]] std::string_view intern(std::string s) {
        interned_.push_back(std::make_unique<std::string>(std::move(s)));
        return *interned_.back();
    }

private:
    std::unordered_map<std::string, MacroDef>       macros_;
    std::vector<std::unique_ptr<std::string>>       interned_;
};

}  // namespace cdi::frontend
