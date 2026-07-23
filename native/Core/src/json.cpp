#include "core/json.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace cdi::core::json {

namespace {

void escape(const std::string& s, std::string& out) {
    out += '"';
    for (char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8]; std::snprintf(buf, sizeof(buf), "\\u%04x", c & 0xff);
                    out += buf;
                } else out += c;
        }
    }
    out += '"';
}

void number(double n, std::string& out) {
    // Integers print without a decimal point (our values are integral).
    if (n == std::floor(n) && std::fabs(n) < 9.0e15) {
        char buf[32]; std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(n)); out += buf;
    } else {
        char buf[32]; std::snprintf(buf, sizeof(buf), "%.17g", n); out += buf;
    }
}

void indent_to(std::string& out, int indent, int depth) {
    if (indent <= 0) return;
    out += '\n';
    out.append(static_cast<std::size_t>(indent) * static_cast<std::size_t>(depth), ' ');
}

}  // namespace

void Value::dump_to(std::string& out, int indent, int depth) const {
    switch (type_) {
        case Type::Null:   out += "null"; break;
        case Type::Bool:   out += bool_ ? "true" : "false"; break;
        case Type::Number: number(num_, out); break;
        case Type::String: escape(str_, out); break;
        case Type::Array: {
            if (elems_.empty()) { out += "[]"; break; }
            out += '[';
            for (std::size_t i = 0; i < elems_.size(); ++i) {
                if (i) out += ',';
                indent_to(out, indent, depth + 1);
                elems_[i].dump_to(out, indent, depth + 1);
            }
            indent_to(out, indent, depth);
            out += ']';
            break;
        }
        case Type::Object: {
            if (members_.empty()) { out += "{}"; break; }
            out += '{';
            for (std::size_t i = 0; i < members_.size(); ++i) {
                if (i) out += ',';
                indent_to(out, indent, depth + 1);
                escape(members_[i].first, out);
                out += indent > 0 ? ": " : ":";
                members_[i].second.dump_to(out, indent, depth + 1);
            }
            indent_to(out, indent, depth);
            out += '}';
            break;
        }
    }
}

std::string Value::dump(int indent) const {
    std::string out; dump_to(out, indent, 0); return out;
}

//------------------------------------------------------------------------------
namespace {

struct Parser {
    std::string_view s;
    std::size_t pos = 0;
    std::string* err;

    void skip_ws() { while (pos < s.size() && (s[pos]==' '||s[pos]=='\t'||s[pos]=='\n'||s[pos]=='\r')) ++pos; }
    char peek() const { return pos < s.size() ? s[pos] : '\0'; }
    bool fail(const char* m) { if (err && err->empty()) *err = m; return false; }

    bool parse_value(Value& out) {
        skip_ws();
        char c = peek();
        if (c == '{') return parse_object(out);
        if (c == '[') return parse_array(out);
        if (c == '"') { std::string str; if (!parse_string(str)) return false; out = Value::of(std::move(str)); return true; }
        if (c == 't' || c == 'f') return parse_bool(out);
        if (c == 'n') return parse_null(out);
        if (c == '-' || (c >= '0' && c <= '9')) return parse_number(out);
        return fail("unexpected token");
    }
    bool parse_string(std::string& out) {
        if (peek() != '"') return fail("expected string");
        ++pos;
        while (pos < s.size()) {
            char c = s[pos++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos >= s.size()) return fail("bad escape");
                char e = s[pos++];
                switch (e) {
                    case '"': out += '"'; break; case '\\': out += '\\'; break;
                    case '/': out += '/'; break; case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break; case 't': out += '\t'; break;
                    case 'b': out += '\b'; break; case 'f': out += '\f'; break;
                    case 'u': {
                        if (pos + 4 > s.size()) return fail("bad \\u");
                        int cp = 0;
                        for (int i = 0; i < 4; ++i) { char h = s[pos++]; cp <<= 4;
                            if (h>='0'&&h<='9') cp += h-'0'; else if (h>='a'&&h<='f') cp += 10+h-'a';
                            else if (h>='A'&&h<='F') cp += 10+h-'A'; else return fail("bad hex"); }
                        if (cp < 0x80) out += static_cast<char>(cp);
                        else out += '?';   // non-ASCII unicode not needed for our schema
                        break;
                    }
                    default: return fail("bad escape char");
                }
            } else out += c;
        }
        return fail("unterminated string");
    }
    bool parse_number(Value& out) {
        std::size_t start = pos;
        if (peek() == '-') ++pos;
        while (pos < s.size() && ((s[pos]>='0'&&s[pos]<='9')||s[pos]=='.'||s[pos]=='e'||s[pos]=='E'||s[pos]=='+'||s[pos]=='-')) ++pos;
        std::string num(s.substr(start, pos - start));
        out = Value::of(std::strtod(num.c_str(), nullptr));
        return true;
    }
    bool parse_bool(Value& out) {
        if (s.compare(pos, 4, "true") == 0) { pos += 4; out = Value::of(true); return true; }
        if (s.compare(pos, 5, "false") == 0) { pos += 5; out = Value::of(false); return true; }
        return fail("bad literal");
    }
    bool parse_null(Value& out) {
        if (s.compare(pos, 4, "null") == 0) { pos += 4; out = Value{}; return true; }
        return fail("bad literal");
    }
    bool parse_array(Value& out) {
        out = Value::make_array(); ++pos; skip_ws();
        if (peek() == ']') { ++pos; return true; }
        for (;;) {
            Value v; if (!parse_value(v)) return false; out.push(std::move(v));
            skip_ws(); char c = peek();
            if (c == ',') { ++pos; continue; }
            if (c == ']') { ++pos; return true; }
            return fail("expected , or ]");
        }
    }
    bool parse_object(Value& out) {
        out = Value::make_object(); ++pos; skip_ws();
        if (peek() == '}') { ++pos; return true; }
        for (;;) {
            skip_ws();
            std::string key; if (!parse_string(key)) return false;
            skip_ws(); if (peek() != ':') return fail("expected :"); ++pos;
            Value v; if (!parse_value(v)) return false; out.set(std::move(key), std::move(v));
            skip_ws(); char c = peek();
            if (c == ',') { ++pos; continue; }
            if (c == '}') { ++pos; return true; }
            return fail("expected , or }");
        }
    }
};

}  // namespace

Value parse(std::string_view text, std::string& error) {
    error.clear();
    Parser p{text, 0, &error};
    Value v;
    if (!p.parse_value(v)) return Value{};
    return v;
}

}  // namespace cdi::core::json
