// A small JSON reader and writer, enough for patch files and settings. Objects keep their keys in
// file order so a saved file reads the way it was written.
#pragma once
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gx::json {

struct Value {
  enum Type : unsigned char { Null, Bool, Num, Str, Arr, Obj };
  Type type = Null;
  bool b = false;
  double n = 0;
  std::string s;
  std::vector<Value> a;
  std::vector<std::pair<std::string, Value>> o;

  Value() = default;
  Value(bool v) : type(Bool), b(v) {}
  Value(double v) : type(Num), n(v) {}
  Value(int v) : type(Num), n(v) {}
  Value(const char* v) : type(Str), s(v) {}
  Value(std::string v) : type(Str), s(std::move(v)) {}
  static Value array() { Value v; v.type = Arr; return v; }
  static Value object() { Value v; v.type = Obj; return v; }

  bool isNull() const { return type == Null; }
  bool isBool() const { return type == Bool; }
  bool isNum() const { return type == Num; }
  bool isStr() const { return type == Str; }
  bool isArr() const { return type == Arr; }
  bool isObj() const { return type == Obj; }

  const Value* find(std::string_view key) const {
    if (type == Obj)
      for (const auto& kv : o)
        if (kv.first == key) return &kv.second;
    return nullptr;
  }
  Value& set(std::string key, Value v) {
    type = Obj;
    for (auto& kv : o)
      if (kv.first == key) { kv.second = std::move(v); return kv.second; }
    o.emplace_back(std::move(key), std::move(v));
    return o.back().second;
  }
  Value& push(Value v) { type = Arr; a.push_back(std::move(v)); return a.back(); }
  std::string str(std::string_view key, std::string def = {}) const { const Value* v = find(key); return v && v->isStr() ? v->s : def; }
  double num(std::string_view key, double def = 0) const { const Value* v = find(key); return v && v->isNum() ? v->n : def; }
  bool flag(std::string_view key, bool def = false) const { const Value* v = find(key); return v && v->isBool() ? v->b : def; }
};

// On failure returns false and, if asked, says where.
bool parse(std::string_view text, Value& out, std::string* error = nullptr);
// indent < 0: one line. Small flat arrays and objects stay on one line either way once nested
// deeper than `inlineDepth`.
std::string dump(const Value& v, int indent = 2, int inlineDepth = 3);

}  // namespace gx::json
