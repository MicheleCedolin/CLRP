// clrp_json.hpp -- small self-contained JSON value (parse + Python-compatible dump) and Python float repr.  No dependencies.
#pragma once
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <algorithm>

namespace cjson {

// Python float.__repr__ / str(): shortest round-trip digits, fixed notation for 1e-4 <= |x| < 1e16, else d.ddde+XX
inline std::string py_float_repr(double x) {
    if (std::isnan(x)) return "nan";
    if (std::isinf(x)) return x < 0 ? "-inf" : "inf";
    if (x == 0.0) return std::signbit(x) ? "-0.0" : "0.0";
    char buf[48]; int prec = 1;
    for (; prec <= 17; prec++) { std::snprintf(buf, sizeof buf, "%.*e", prec - 1, x); if (std::strtod(buf, nullptr) == x) break; }
    std::string s(buf); bool neg = false; size_t i = 0;
    if (s[0] == '-') { neg = true; i = 1; }
    size_t e = s.find('e'); std::string mant = s.substr(i, e - i); int ex = std::atoi(s.c_str() + e + 1);
    std::string digits; for (char c : mant) if (c != '.') digits.push_back(c);
    while (digits.size() > 1 && digits.back() == '0') digits.pop_back();
    std::string out = neg ? "-" : "";
    if (ex < -4 || ex >= 16) {
        out += digits.substr(0, 1); if (digits.size() > 1) { out += "."; out += digits.substr(1); }
        char eb[16]; std::snprintf(eb, sizeof eb, "e%c%02d", ex < 0 ? '-' : '+', std::abs(ex)); out += eb;
    } else if (ex >= 0) {
        if ((int)digits.size() <= ex + 1) { out += digits; out.append(ex + 1 - digits.size(), '0'); out += ".0"; }
        else { out += digits.substr(0, ex + 1); out += "."; out += digits.substr(ex + 1); }
    } else {
        out += "0."; out.append(-ex - 1, '0'); out += digits;
    }
    return out;
}

struct Value {
    enum Type { Null, Bool, Int, Real, Str, Arr, Obj } t = Null;
    bool b = false; long long i = 0; double d = 0; std::string s;
    std::vector<Value> a; std::vector<std::pair<std::string, Value>> o;

    Value() = default;
    Value(std::nullptr_t) {}
    Value(bool v) : t(Bool), b(v) {}
    Value(int v) : t(Int), i(v) {}
    Value(long v) : t(Int), i(v) {}
    Value(long long v) : t(Int), i(v) {}
    Value(unsigned long v) : t(Int), i((long long)v) {}
    Value(double v) : t(Real), d(v) {}
    Value(const char* v) : t(Str), s(v) {}
    Value(const std::string& v) : t(Str), s(v) {}
    static Value array() { Value v; v.t = Arr; return v; }
    static Value object() { Value v; v.t = Obj; return v; }

    bool is_null() const { return t == Null; }
    bool is_num() const { return t == Int || t == Real; }
    bool is_str() const { return t == Str; }
    bool is_arr() const { return t == Arr; }
    bool is_obj() const { return t == Obj; }
    double num() const { if (t == Int) return (double)i; if (t == Real) return d; throw std::runtime_error("json: number expected"); }
    long long integer() const { if (t == Int) return i; if (t == Real) return (long long)d; throw std::runtime_error("json: integer expected"); }
    const std::string& str() const { if (t != Str) throw std::runtime_error("json: string expected"); return s; }
    bool boolean() const { if (t == Bool) return b; throw std::runtime_error("json: bool expected"); }
    size_t size() const { return t == Arr ? a.size() : o.size(); }

    Value& set(const std::string& k, Value v) {
        if (t != Obj) throw std::runtime_error("json: not an object");
        for (auto& kv : o) if (kv.first == k) { kv.second = std::move(v); return kv.second; }
        o.emplace_back(k, std::move(v)); return o.back().second;
    }
    void push(Value v) { if (t != Arr) throw std::runtime_error("json: not an array"); a.push_back(std::move(v)); }
    const Value* find(const std::string& k) const { if (t != Obj) return nullptr; for (auto& kv : o) if (kv.first == k) return &kv.second; return nullptr; }
    bool has(const std::string& k) const { return find(k) != nullptr; }
    const Value& at(const std::string& k) const { auto* p = find(k); if (!p) throw std::runtime_error("json: missing key '" + k + "'"); return *p; }
    const Value& operator[](const std::string& k) const { return at(k); }
    const Value& operator[](size_t k) const { return a.at(k); }

    // Python json.dumps: indent < 0 -> single line (compact: separators ',' ':' ; otherwise ', ' ': ')
    std::string dump(bool compact = true, int indent = -1, bool sort_keys = false) const { std::string out; dump_to(out, compact, indent, sort_keys, 0); return out; }

private:
    static void esc(std::string& out, const std::string& s) {
        out.push_back('"');
        for (size_t k = 0; k < s.size();) {
            unsigned char c = (unsigned char)s[k];
            if (c == '"') { out += "\\\""; k++; } else if (c == '\\') { out += "\\\\"; k++; }
            else if (c == '\n') { out += "\\n"; k++; } else if (c == '\r') { out += "\\r"; k++; } else if (c == '\t') { out += "\\t"; k++; }
            else if (c == '\b') { out += "\\b"; k++; } else if (c == '\f') { out += "\\f"; k++; }
            else if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); out += b; k++; }
            else if (c < 0x80) { out.push_back((char)c); k++; }
            else {                                           // UTF-8 -> \uXXXX (ensure_ascii)
                unsigned cp = 0; int len = (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
                cp = len == 2 ? (c & 0x1f) : len == 3 ? (c & 0x0f) : len == 4 ? (c & 0x07) : c;
                for (int q = 1; q < len && k + q < s.size(); q++) cp = (cp << 6) | ((unsigned char)s[k + q] & 0x3f);
                k += len; char b[16];
                if (cp >= 0x10000) { cp -= 0x10000; std::snprintf(b, sizeof b, "\\u%04x\\u%04x", 0xd800 + (cp >> 10), 0xdc00 + (cp & 0x3ff)); }
                else std::snprintf(b, sizeof b, "\\u%04x", cp);
                out += b;
            }
        }
        out.push_back('"');
    }
    void dump_to(std::string& out, bool compact, int indent, bool sort_keys, int level) const {
        const char* isep = compact ? "," : (indent >= 0 ? "," : ", "); const char* ksep = compact ? ":" : ": ";
        auto nl = [&](int lv) { if (indent >= 0) { out.push_back('\n'); out.append((size_t)indent * lv, ' '); } };
        switch (t) {
        case Null: out += "null"; break;
        case Bool: out += b ? "true" : "false"; break;
        case Int: out += std::to_string(i); break;
        case Real: out += std::isnan(d) ? "NaN" : std::isinf(d) ? (d < 0 ? "-Infinity" : "Infinity") : py_float_repr(d); break;
        case Str: esc(out, s); break;
        case Arr:
            if (a.empty()) { out += "[]"; break; }
            out.push_back('[');
            for (size_t k = 0; k < a.size(); k++) { if (k) out += isep; nl(level + 1); a[k].dump_to(out, compact, indent, sort_keys, level + 1); }
            nl(level); out.push_back(']'); break;
        case Obj: {
            if (o.empty()) { out += "{}"; break; }
            std::vector<const std::pair<std::string, Value>*> items; for (auto& kv : o) items.push_back(&kv);
            if (sort_keys) std::stable_sort(items.begin(), items.end(), [](auto* x, auto* y) { return x->first < y->first; });
            out.push_back('{');
            for (size_t k = 0; k < items.size(); k++) { if (k) out += isep; nl(level + 1); esc(out, items[k]->first); out += ksep; items[k]->second.dump_to(out, compact, indent, sort_keys, level + 1); }
            nl(level); out.push_back('}'); break; }
        }
    }
};

class Parser {
public:
    explicit Parser(const std::string& text) : s_(text) {}
    Value parse() { skip(); Value v = value(); skip(); if (p_ != s_.size()) fail("trailing characters"); return v; }
private:
    const std::string& s_; size_t p_ = 0;
    [[noreturn]] void fail(const std::string& m) { throw std::runtime_error("json parse error at " + std::to_string(p_) + ": " + m); }
    void skip() { while (p_ < s_.size() && (s_[p_] == ' ' || s_[p_] == '\n' || s_[p_] == '\r' || s_[p_] == '\t')) p_++; }
    bool lit(const char* w) { size_t n = std::char_traits<char>::length(w); if (s_.compare(p_, n, w) == 0) { p_ += n; return true; } return false; }
    Value value() {
        if (p_ >= s_.size()) fail("unexpected end");
        char c = s_[p_];
        if (c == '{') {
            p_++; Value v = Value::object(); skip();
            if (p_ < s_.size() && s_[p_] == '}') { p_++; return v; }
            while (true) {
                skip(); if (p_ >= s_.size() || s_[p_] != '"') fail("key expected");
                std::string k = string(); skip(); if (p_ >= s_.size() || s_[p_] != ':') fail("':' expected"); p_++; skip();
                v.set(k, value()); skip();
                if (p_ < s_.size() && s_[p_] == ',') { p_++; continue; }
                if (p_ < s_.size() && s_[p_] == '}') { p_++; return v; }
                fail("',' or '}' expected");
            }
        }
        if (c == '[') {
            p_++; Value v = Value::array(); skip();
            if (p_ < s_.size() && s_[p_] == ']') { p_++; return v; }
            while (true) {
                skip(); v.push(value()); skip();
                if (p_ < s_.size() && s_[p_] == ',') { p_++; continue; }
                if (p_ < s_.size() && s_[p_] == ']') { p_++; return v; }
                fail("',' or ']' expected");
            }
        }
        if (c == '"') return Value(string());
        if (lit("true")) return Value(true);
        if (lit("false")) return Value(false);
        if (lit("null")) return Value();
        if (lit("NaN")) return Value(std::nan(""));
        if (lit("Infinity")) return Value(HUGE_VAL);
        if (lit("-Infinity")) return Value(-HUGE_VAL);
        return number();
    }
    Value number() {
        size_t b = p_; bool real = false;
        if (p_ < s_.size() && (s_[p_] == '-' || s_[p_] == '+')) p_++;
        while (p_ < s_.size() && (std::isdigit((unsigned char)s_[p_]) || s_[p_] == '.' || s_[p_] == 'e' || s_[p_] == 'E' || s_[p_] == '-' || s_[p_] == '+')) {
            if (s_[p_] == '.' || s_[p_] == 'e' || s_[p_] == 'E') real = true;
            p_++;
        }
        if (b == p_) fail("value expected");
        std::string tok = s_.substr(b, p_ - b);
        if (!real) { errno = 0; char* end = nullptr; long long v = std::strtoll(tok.c_str(), &end, 10); if (errno == 0 && *end == 0) return Value(v); }
        return Value(std::strtod(tok.c_str(), nullptr));
    }
    static void utf8(std::string& out, unsigned cp) {
        if (cp < 0x80) out.push_back((char)cp);
        else if (cp < 0x800) { out.push_back((char)(0xc0 | (cp >> 6))); out.push_back((char)(0x80 | (cp & 0x3f))); }
        else if (cp < 0x10000) { out.push_back((char)(0xe0 | (cp >> 12))); out.push_back((char)(0x80 | ((cp >> 6) & 0x3f))); out.push_back((char)(0x80 | (cp & 0x3f))); }
        else { out.push_back((char)(0xf0 | (cp >> 18))); out.push_back((char)(0x80 | ((cp >> 12) & 0x3f))); out.push_back((char)(0x80 | ((cp >> 6) & 0x3f))); out.push_back((char)(0x80 | (cp & 0x3f))); }
    }
    std::string string() {
        p_++; std::string out;
        while (true) {
            if (p_ >= s_.size()) fail("unterminated string");
            char c = s_[p_++];
            if (c == '"') return out;
            if (c != '\\') { out.push_back(c); continue; }
            if (p_ >= s_.size()) fail("bad escape");
            char e = s_[p_++];
            switch (e) {
            case '"': out.push_back('"'); break; case '\\': out.push_back('\\'); break; case '/': out.push_back('/'); break;
            case 'b': out.push_back('\b'); break; case 'f': out.push_back('\f'); break; case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break; case 't': out.push_back('\t'); break;
            case 'u': {
                auto hex4 = [&]() { if (p_ + 4 > s_.size()) fail("bad \\u"); unsigned v = (unsigned)std::strtoul(s_.substr(p_, 4).c_str(), nullptr, 16); p_ += 4; return v; };
                unsigned cp = hex4();
                if (cp >= 0xd800 && cp < 0xdc00 && s_.compare(p_, 2, "\\u") == 0) { p_ += 2; unsigned lo = hex4(); cp = 0x10000 + ((cp - 0xd800) << 10) + (lo - 0xdc00); }
                utf8(out, cp); break; }
            default: fail("bad escape");
            }
        }
    }
};

inline Value parse(const std::string& text) { return Parser(text).parse(); }

}  // namespace cjson
