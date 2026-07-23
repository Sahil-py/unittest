// pp_eval.cpp - the #if / #elif constant-expression evaluator (C17 6.10.1).
//
// Pipeline:  handle `defined`  ->  macro-expand  ->  remaining identifiers become 0  ->
//            parse & evaluate an integer constant expression.
//
// Kept separate from preprocessor.cpp because it is a self-contained recursive-descent
// evaluator with its own number/char parsing, and folding it in would bury the directive
// machinery.

#include "frontend/preprocessor.h"

#include "core/utf8.h"

#include <cstdint>

namespace cdi::frontend {

namespace {

// Parse an integer literal spelling (pp-number that is an integer) to a value.
std::int64_t parse_int(std::string_view s, bool& is_unsigned) {
    is_unsigned = false;
    std::size_t i = 0;
    int base = 10;
    if (s.size() >= 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { base = 16; i = 2; }
    else if (s.size() >= 2 && s[0] == '0' && (s[1] == 'b' || s[1] == 'B')) { base = 2; i = 2; }
    else if (s.size() >= 1 && s[0] == '0') { base = 8; i = 1; }

    std::uint64_t v = 0;
    for (; i < s.size(); ++i) {
        const char c = s[i];
        int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = 10 + (c - 'a');
        else if (c >= 'A' && c <= 'F') d = 10 + (c - 'A');
        else if (c == 'u' || c == 'U') { is_unsigned = true; continue; }
        else if (c == 'l' || c == 'L') { continue; }
        else break;   // suffix or stray
        if (d >= base) break;
        v = v * static_cast<std::uint64_t>(base) + static_cast<std::uint64_t>(d);
    }
    return static_cast<std::int64_t>(v);
}

// Parse a char constant spelling ('a', '\n', L'x') to its integer value.
std::int64_t parse_char(std::string_view s) {
    std::size_t i = 0;
    while (i < s.size() && s[i] != '\'') ++i;   // skip prefix
    if (i < s.size()) ++i;                       // opening '
    if (i >= s.size()) return 0;
    if (s[i] == '\\' && i + 1 < s.size()) {
        const char e = s[i + 1];
        switch (e) {
            case 'n': return '\n';  case 't': return '\t';  case 'r': return '\r';
            case '0': return 0;     case '\\': return '\\'; case '\'': return '\'';
            case '"': return '"';   case 'a': return 7;     case 'b': return 8;
            case 'f': return 12;    case 'v': return 11;
            case 'x': {
                std::int64_t v = 0;
                for (std::size_t j = i + 2; j < s.size() && core::utf8::is_hex_digit(s[j]); ++j) {
                    const char c = s[j];
                    int d = (c <= '9') ? c - '0' : (core::utf8::is_alpha(c) ? (10 + (c | 0x20) - 'a') : 0);
                    v = v * 16 + d;
                }
                return v;
            }
            default: return static_cast<unsigned char>(e);
        }
    }
    return static_cast<unsigned char>(s[i]);
}

// Recursive-descent evaluator over a flat token list. Signed 64-bit arithmetic (adequate for
// real conditional code: version checks, feature flags, defined()).
struct Eval {
    const std::vector<Token>& t;
    std::size_t i = 0;
    bool ok = true;

    const Token& cur() const { static Token eof{}; return i < t.size() ? t[i] : eof; }
    bool is(std::string_view p) const { return cur().is_punct(p); }
    bool eat(std::string_view p) { if (is(p)) { ++i; return true; } return false; }

    std::int64_t primary() {
        const Token& c = cur();
        if (c.is_punct("(")) { ++i; std::int64_t v = ternary(); eat(")"); return v; }
        if (c.kind == TokenKind::PpNumber)   { ++i; bool u; return parse_int(c.text, u); }
        if (c.kind == TokenKind::CharConstant) { ++i; return parse_char(c.text); }
        if (c.kind == TokenKind::Identifier) { ++i; return 0; }   // undefined -> 0
        ok = false; return 0;
    }
    std::int64_t unary() {
        if (eat("!")) return !unary();
        if (eat("~")) return ~unary();
        if (eat("-")) return -unary();
        if (eat("+")) return unary();
        return primary();
    }
    std::int64_t mul() {
        std::int64_t v = unary();
        for (;;) {
            if (eat("*")) v = v * unary();
            else if (eat("/")) { std::int64_t d = unary(); v = d ? v / d : 0; }
            else if (eat("%")) { std::int64_t d = unary(); v = d ? v % d : 0; }
            else break;
        }
        return v;
    }
    std::int64_t add() {
        std::int64_t v = mul();
        for (;;) { if (eat("+")) v = v + mul(); else if (eat("-")) v = v - mul(); else break; }
        return v;
    }
    std::int64_t shift() {
        std::int64_t v = add();
        for (;;) {
            if (eat("<<")) v = v << (add() & 63);
            else if (eat(">>")) v = v >> (add() & 63);
            else break;
        }
        return v;
    }
    std::int64_t rel() {
        std::int64_t v = shift();
        for (;;) {
            if (eat("<=")) v = v <= shift();
            else if (eat(">=")) v = v >= shift();
            else if (eat("<")) v = v < shift();
            else if (eat(">")) v = v > shift();
            else break;
        }
        return v;
    }
    std::int64_t eq() {
        std::int64_t v = rel();
        for (;;) { if (eat("==")) v = v == rel(); else if (eat("!=")) v = v != rel(); else break; }
        return v;
    }
    std::int64_t band() { std::int64_t v = eq();   while (eat("&")) v = v & eq();   return v; }
    std::int64_t bxor() { std::int64_t v = band(); while (eat("^")) v = v ^ band(); return v; }
    std::int64_t bor()  { std::int64_t v = bxor(); while (eat("|")) v = v | bxor(); return v; }
    std::int64_t land() {
        std::int64_t v = bor();
        while (eat("&&")) { std::int64_t r = bor(); v = (v && r); }
        return v;
    }
    std::int64_t lor() {
        std::int64_t v = land();
        while (eat("||")) { std::int64_t r = land(); v = (v || r); }
        return v;
    }
    std::int64_t ternary() {
        std::int64_t c = lor();
        if (eat("?")) {
            std::int64_t a = ternary();
            eat(":");
            std::int64_t b = ternary();
            return c ? a : b;
        }
        return c;
    }
};

}  // namespace

bool Preprocessor::eval_condition(std::vector<Token> line) {
    // Step 1: resolve `defined X` and `defined(X)` BEFORE macro expansion.
    std::vector<Token> after_defined;
    for (std::size_t i = 0; i < line.size(); ++i) {
        if (line[i].kind == TokenKind::Identifier && line[i].text == "defined") {
            std::size_t j = i + 1;
            bool paren = false;
            if (j < line.size() && line[j].is_punct("(")) { paren = true; ++j; }
            bool def = false;
            if (j < line.size() && line[j].kind == TokenKind::Identifier) {
                def = macros_.defined(line[j].text);
                ++j;
            }
            if (paren && j < line.size() && line[j].is_punct(")")) ++j;
            after_defined.push_back(synth(TokenKind::PpNumber, def ? "1" : "0", line[i].span));
            i = j - 1;
            continue;
        }
        after_defined.push_back(line[i]);
    }

    // Step 2: macro-expand.
    std::vector<Token> expanded = fully_expand(std::move(after_defined));

    // Step 3: any identifier left (an undefined macro, or a keyword like `true`) becomes 0.
    // `true`/`false` map to 1/0 for C23-ish headers; everything else is 0.
    std::vector<Token> ev;
    for (Token& t : expanded) {
        if (t.kind == TokenKind::Identifier) {
            if (t.text == "true")  { ev.push_back(synth(TokenKind::PpNumber, "1", t.span)); continue; }
            ev.push_back(synth(TokenKind::PpNumber, "0", t.span));   // false / undefined / kw
            continue;
        }
        if (t.kind == TokenKind::Comment || t.kind == TokenKind::NewLine) continue;
        ev.push_back(t);
    }

    // Step 4: evaluate.
    Eval e{ev};
    const std::int64_t v = e.ternary();
    return v != 0;
}

}  // namespace cdi::frontend
