// engine/translation_unit_provider.h - the seam: how a TU is OBTAINED vs how it is CONSUMED.
//
// PURPOSE (ADR-017 M5)
//   Separates "obtain a parseable translation unit from a source path" from "parse + analyse it".
//   A provider LOADS the source and turns it into a token stream. It does NOT parse - the caller
//   parses `tokens`. Concrete providers differ only in HOW preprocessing happens:
//     * RenderedProvider (this milestone) - our own preprocessor + rendered macros + generated
//       headers. The current path, byte-for-byte unchanged.
//     * compiler-driven providers (later) - run the real compiler's `-E` and parse the .i.
//
//   This is a pure architectural seam. It introduces no behaviour of its own.
//
// LIFETIME NOTE (load-bearing)
//   A token's `text` is a view into memory owned by the preprocessor (its arena + interned macro
//   spellings). That memory MUST outlive parsing. `TranslationUnit` therefore carries `backing`,
//   an opaque owner of the preprocessor, so the tokens stay valid until the TranslationUnit dies.
//   This mirrors the previous inline code, where the Preprocessor local outlived the Parser.
//
// DEPENDENCIES  core (FileId), frontend/token.h. SourceManager/Preprocessor forward-declared.

#pragma once

#include "core/source_location.h"
#include "frontend/token.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace cdi::frontend { class SourceManager; class Preprocessor; }

namespace cdi::engine {

struct TranslationUnit {
    core::FileId                 file = core::FileId::Invalid;
    std::vector<frontend::Token> tokens;

    enum class Status : std::uint8_t { Ok, LoadFailed, PreprocessFailed };
    Status status = Status::LoadFailed;

    // Keeps the token-backing memory alive (the preprocessor owns it). Opaque to consumers; must
    // outlive parsing. Set by the provider.
    std::shared_ptr<frontend::Preprocessor> backing;

    [[nodiscard]] bool ok() const noexcept { return status == Status::Ok; }
};

// The seam. Concrete providers implement obtain(); the engine calls it instead of preprocessing
// inline. A provider never parses.
class ITranslationUnitProvider {
public:
    virtual ~ITranslationUnitProvider() = default;

    [[nodiscard]] virtual TranslationUnit obtain(
        frontend::SourceManager& sm, const std::string& source_path,
        const std::vector<std::string>& include_dirs) = 0;
};

}  // namespace cdi::engine
