#include "json.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace gx::json {
namespace {

struct Parser {
  std::string_view t;
  size_t i = 0;
  std::string err;
  int depth = 0;

  bool fail(const char* what) {
    if (err.empty()) {
      int line = 1;
      for (size_t k = 0; k < i && k < t.size(); k++) line += t[k] == '\n';
      err = std::string(what) + " at line " + std::to_string(line);
    }
    return false;
  }
  void ws() {
    for (;;) {
      while (i < t.size() && (t[i] == ' ' || t[i] == '\t' || t[i] == '\n' || t[i] == '\r')) i++;
      if (i + 1 < t.size() && t[i] == '/' && t[i + 1] == '/') {          // line comments, for hand-edited files
        while (i < t.size() && t[i] != '\n') i++;
        continue;
      }
      return;
    }
  }
  bool lit(std::string_view w) {
    if (t.substr(i, w.size()) != w) return false;
    i += w.size();
    return true;
  }
  static void utf8(std::string& s, unsigned c) {
    if (c < 0x80) s += char(c);
    else if (c < 0x800) { s += char(0xC0 | (c >> 6)); s += char(0x80 | (c & 0x3F)); }
    else if (c < 0x10000) { s += char(0xE0 | (c >> 12)); s += char(0x80 | ((c >> 6) & 0x3F)); s += char(0x80 | (c & 0x3F)); }
    else { s += char(0xF0 | (c >> 18)); s += char(0x80 | ((c >> 12) & 0x3F)); s += char(0x80 | ((c >> 6) & 0x3F)); s += char(0x80 | (c & 0x3F)); }
  }
  bool hex4(unsigned& c) {
    if (i + 4 > t.size()) return false;
    c = 0;
    for (int k = 0; k < 4; k++) {
      const char h = t[i++];
      c <<= 4;
      if (h >= '0' && h <= '9') c |= unsigned(h - '0');
      else if (h >= 'a' && h <= 'f') c |= unsigned(h - 'a' + 10);
      else if (h >= 'A' && h <= 'F') c |= unsigned(h - 'A' + 10);
      else return false;
    }
    return true;
  }
  bool string(std::string& s) {
    if (i >= t.size() || t[i] != '"') return fail("expected a string");
    i++;
    while (i < t.size()) {
      const char c = t[i++];
      if (c == '"') return true;
      if (c != '\\') { s += c; continue; }
      if (i >= t.size()) break;
      const char e = t[i++];
      switch (e) {
        case 'n': s += '\n'; break;
        case 't': s += '\t'; break;
        case 'r': s += '\r'; break;
        case 'b': s += '\b'; break;
        case 'f': s += '\f'; break;
        case 'u': {
          unsigned c1 = 0;
          if (!hex4(c1)) return fail("bad \\u escape");
          if (c1 >= 0xD800 && c1 < 0xDC00 && i + 1 < t.size() && t[i] == '\\' && t[i + 1] == 'u') {
            i += 2;
            unsigned c2 = 0;
            if (!hex4(c2)) return fail("bad \\u escape");
            c1 = 0x10000 + ((c1 - 0xD800) << 10) + (c2 - 0xDC00);
          }
          utf8(s, c1);
          break;
        }
        default: s += e;
      }
    }
    return fail("unterminated string");
  }
  bool value(Value& v) {
    if (++depth > 64) return fail("nested too deeply");
    ws();
    if (i >= t.size()) return fail("unexpected end");
    const char c = t[i];
    bool ok = true;
    if (c == '{') {
      i++;
      v = Value::object();
      ws();
      if (i < t.size() && t[i] == '}') i++;
      else for (;;) {
        ws();
        std::string k;
        if (!string(k)) { ok = false; break; }
        ws();
        if (i >= t.size() || t[i] != ':') { ok = fail("expected ':'"); break; }
        i++;
        Value x;
        if (!value(x)) { ok = false; break; }
        v.o.emplace_back(std::move(k), std::move(x));
        ws();
        if (i < t.size() && t[i] == ',') { i++; ws(); if (i < t.size() && t[i] == '}') { i++; break; } continue; }
        if (i < t.size() && t[i] == '}') { i++; break; }
        ok = fail("expected ',' or '}'");
        break;
      }
    } else if (c == '[') {
      i++;
      v = Value::array();
      ws();
      if (i < t.size() && t[i] == ']') i++;
      else for (;;) {
        Value x;
        if (!value(x)) { ok = false; break; }
        v.a.push_back(std::move(x));
        ws();
        if (i < t.size() && t[i] == ',') { i++; ws(); if (i < t.size() && t[i] == ']') { i++; break; } continue; }
        if (i < t.size() && t[i] == ']') { i++; break; }
        ok = fail("expected ',' or ']'");
        break;
      }
    } else if (c == '"') {
      v = Value(std::string());
      ok = string(v.s);
    } else if (lit("true")) v = Value(true);
    else if (lit("false")) v = Value(false);
    else if (lit("null")) v = Value();
    else {
      const size_t s0 = i;
      if (i < t.size() && (t[i] == '-' || t[i] == '+')) i++;
      while (i < t.size() && ((t[i] >= '0' && t[i] <= '9') || t[i] == '.' || t[i] == 'e' || t[i] == 'E' || t[i] == '-' || t[i] == '+')) i++;
      if (i == s0) ok = fail("unexpected character");
      else {
        const std::string num(t.substr(s0, i - s0));
        char* end = nullptr;
        const double d = std::strtod(num.c_str(), &end);
        if (end == num.c_str() || *end) ok = fail("bad number");
        else v = Value(d);
      }
    }
    depth--;
    return ok;
  }
};

void quote(std::string& out, std::string_view s) {
  out += '"';
  for (const char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\t': out += "\\t"; break;
      case '\r': out += "\\r"; break;
      default:
        if (static_cast<unsigned char>(c) < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", unsigned(c)); out += b; }
        else out += c;
    }
  }
  out += '"';
}

void number(std::string& out, double n) {
  if (!std::isfinite(n)) { out += "0"; return; }
  if (n == std::floor(n) && std::abs(n) < 1e15) { char b[32]; std::snprintf(b, sizeof b, "%.0f", n); out += b; return; }
  char b[40];
  std::snprintf(b, sizeof b, "%.6g", n);   // parameter values are floats: six digits is all there is
  out += b;
}

void write(std::string& out, const Value& v, int indent, int level, int inlineDepth) {
  const bool flat = indent < 0 || level >= inlineDepth;
  auto nl = [&](int lv) {
    if (flat) return;
    out += '\n';
    out.append(size_t(indent * lv), ' ');
  };
  switch (v.type) {
    case Value::Null: out += "null"; break;
    case Value::Bool: out += v.b ? "true" : "false"; break;
    case Value::Num: number(out, v.n); break;
    case Value::Str: quote(out, v.s); break;
    case Value::Arr:
      if (v.a.empty()) { out += "[]"; break; }
      out += '[';
      for (size_t k = 0; k < v.a.size(); k++) {
        if (k) out += flat ? ", " : ",";
        nl(level + 1);
        write(out, v.a[k], indent, level + 1, inlineDepth);
      }
      nl(level);
      out += ']';
      break;
    case Value::Obj:
      if (v.o.empty()) { out += "{}"; break; }
      out += flat ? "{ " : "{";
      for (size_t k = 0; k < v.o.size(); k++) {
        if (k) out += flat ? ", " : ",";
        nl(level + 1);
        quote(out, v.o[k].first);
        out += ": ";
        write(out, v.o[k].second, indent, level + 1, inlineDepth);
      }
      nl(level);
      out += flat ? " }" : "}";
      break;
  }
}

}  // namespace

bool parse(std::string_view text, Value& out, std::string* error) {
  Parser p;
  p.t = text;
  if (text.size() >= 3 && text.substr(0, 3) == "\xEF\xBB\xBF") p.i = 3;
  Value v;
  bool ok = p.value(v);
  if (ok) { p.ws(); if (p.i != text.size()) ok = p.fail("trailing characters"); }
  if (!ok) { if (error) *error = p.err; return false; }
  out = std::move(v);
  return true;
}

std::string dump(const Value& v, int indent, int inlineDepth) {
  std::string s;
  write(s, v, indent, 0, inlineDepth);
  if (indent >= 0) s += '\n';
  return s;
}

}  // namespace gx::json
