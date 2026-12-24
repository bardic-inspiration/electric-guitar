#include "patches.h"
#include <algorithm>
#include <cmath>
#include "core/math.h"

namespace gx {
namespace {
bool same(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); i++) {
    char x = a[i], y = b[i];
    if (x >= 'A' && x <= 'Z') x = char(x - 'A' + 'a');
    if (y >= 'A' && y <= 'Z') y = char(y - 'A' + 'a');
    if (x != y) return false;
  }
  return true;
}
}  // namespace

PatchBank::PatchBank(const Engine& e) {
  for (int s = 0; s < e.numSlots(); s++) {
    const ModuleInfo& inf = *e.slot(s).info;
    if (inf.kind != Kind::Fx) continue;
    Mod m{ s, &inf, int(ctl_.size()), 0 };
    for (size_t k = 0; k < inf.params.size(); k++) { ctl_.push_back(e.slot(s).p0 + int(k)); off_.push_back(inf.params[k].def); }
    m.on = int(ctl_.size());
    ctl_.push_back(e.slot(s).on);
    off_.push_back(0);
    mods_.push_back(m);
  }
  const int trim = e.paramIndex("out.trim");
  if (trim >= 0) { trim_ = int(ctl_.size()); ctl_.push_back(trim); off_.push_back(0); }
}

bool PatchBank::setting(const Mod& m, const json::Value& s, std::vector<float>& v, std::string& warn) const {
  const ModuleInfo& inf = *m.info;
  auto defaults = [&] { for (size_t k = 0; k < inf.params.size(); k++) v[size_t(m.first) + k] = inf.params[k].def; };
  auto preset = [&](const std::string& name) {
    const PresetDef* pr = inf.preset(name);
    if (!pr) { warn += inf.id + ": no preset \"" + name + "\". "; defaults(); return; }
    const std::vector<float> pv = inf.presetValues(*pr);
    for (size_t k = 0; k < pv.size(); k++) v[size_t(m.first) + k] = pv[k];
  };
  auto overrides = [&](const json::Value& o) {
    for (const auto& [key, val] : o.o) {
      if (key == "on") { v[size_t(m.on)] = val.isBool() ? (val.b ? 1.0f : 0.0f) : (val.n != 0 ? 1.0f : 0.0f); continue; }
      const int k = inf.paramIndex(key);
      if (k < 0) { warn += inf.id + ": no parameter \"" + key + "\". "; continue; }
      const ParamDef& p = inf.params[size_t(k)];
      float x = p.def;
      if (val.isNum()) x = float(val.n);
      else if (val.isBool()) x = val.b ? 1.0f : 0.0f;
      else if (val.isStr()) {
        int idx = -1;
        for (size_t q = 0; q < p.opts.size(); q++)
          if (same(p.opts[q], val.s)) idx = int(q);
        if (idx < 0) { warn += inf.id + "." + key + ": no option \"" + val.s + "\". "; continue; }
        x = float(idx);
      }
      v[size_t(m.first) + size_t(k)] = fit(p, x);
    }
  };

  if (s.isBool()) { v[size_t(m.on)] = s.b ? 1.0f : 0.0f; return true; }
  v[size_t(m.on)] = 1;
  if (s.isStr()) { preset(s.s); return true; }
  if (s.isArr()) {
    if (s.a.empty() || !s.a[0].isStr()) { warn += inf.id + ": expected [\"preset\", {...}]. "; return false; }
    preset(s.a[0].s);
    if (s.a.size() > 1 && s.a[1].isObj()) overrides(s.a[1]);
    return true;
  }
  if (s.isObj()) { defaults(); overrides(s); return true; }
  warn += inf.id + ": unreadable setting. ";
  return false;
}

// Scene A starts from "everything off, at defaults"; scene B starts from scene A, and a setting
// there replaces the module's whole setting (an object form changes single values instead).
bool PatchBank::resolve(const json::Value& fx, std::vector<float>& v, bool isB, std::string& warn) const {
  if (!fx.isObj()) return false;
  for (const auto& [id, s] : fx.o) {
    const Mod* m = nullptr;
    for (const Mod& x : mods_)
      if (x.info->id == id) m = &x;
    if (!m) { warn += "no module \"" + id + "\". "; continue; }
    if (isB && s.isObj()) {
      // in scene B an object edits scene A's values in place
      std::vector<float> keep(v.begin() + m->first, v.begin() + m->first + int(m->info->params.size()));
      setting(*m, s, v, warn);
      for (size_t k = 0; k < keep.size(); k++)
        if (!s.find(m->info->params[k].key)) v[size_t(m->first) + k] = keep[k];
    } else {
      setting(*m, s, v, warn);
    }
  }
  return true;
}

bool PatchBank::addJson(std::string_view text, bool user, std::string* error) {
  json::Value root;
  if (!json::parse(text, root, error)) return false;
  const json::Value* list = root.find("patches");
  if (!list || !list->isArr()) { if (error) *error = "no \"patches\" array"; return false; }
  for (const json::Value& jp : list->a) {
    if (!jp.isObj()) continue;
    Patch p;
    p.name = jp.str("name", "Untitled");
    p.bank = user ? "User" : jp.str("bank", "Factory");
    p.note = jp.str("note");
    p.user = user;
    p.a = off_;
    if (const json::Value* fx = jp.find("fx")) resolve(*fx, p.a, false, p.warnings);
    if (trim_ >= 0) p.a[size_t(trim_)] = clamp(float(jp.num("level", 0)), -18.0f, 18.0f);
    p.b = p.a;
    if (const json::Value* b = jp.find("b"); b && b->isObj()) {
      p.hasB = true;
      resolve(*b, p.b, true, p.warnings);
      if (trim_ >= 0) p.b[size_t(trim_)] = clamp(float(jp.num("levelB", jp.num("level", 0))), -18.0f, 18.0f);
    }
    if (user) {
      const int at = find(p.name);
      if (at >= 0 && patches_[size_t(at)].user) { patches_[size_t(at)] = std::move(p); continue; }
    }
    patches_.push_back(std::move(p));
  }
  return true;
}

bool PatchBank::loadFactory(std::string* error) { return addJson(factoryPatchesJson(), false, error); }

void PatchBank::clearUser() {
  patches_.erase(std::remove_if(patches_.begin(), patches_.end(), [](const Patch& p) { return p.user; }), patches_.end());
}

int PatchBank::find(std::string_view name) const {
  for (size_t i = 0; i < patches_.size(); i++)
    if (patches_[i].name == name) return int(i);
  return -1;
}

std::vector<std::string> PatchBank::banks() const {
  std::vector<std::string> out;
  for (const Patch& p : patches_)
    if (std::find(out.begin(), out.end(), p.bank) == out.end()) out.push_back(p.bank);
  return out;
}

void PatchBank::apply(Engine& e, int i, bool sceneB) const { restore(e, values(i, sceneB)); }

std::vector<float> PatchBank::capture(const Engine& e) const {
  std::vector<float> v(ctl_.size());
  for (size_t k = 0; k < ctl_.size(); k++) v[k] = e.get(ctl_[k]);
  return v;
}

void PatchBank::restore(Engine& e, const std::vector<float>& v) const {
  for (size_t k = 0; k < ctl_.size() && k < v.size(); k++) e.set(ctl_[k], v[k]);
}

json::Value PatchBank::toJson(const std::string& name, const std::string& bank, const std::string& note,
                              const std::vector<float>& a, const std::vector<float>& b) const {
  auto num = [](const ParamDef& p, float x) -> json::Value {
    if (p.isChoice()) return json::Value(p.opts[size_t(clamp(int(x + 0.5f), 0, int(p.opts.size()) - 1))]);
    return json::Value(std::round(double(x) * 1000.0) / 1000.0);
  };
  json::Value jp = json::Value::object();
  jp.set("name", name);
  if (!bank.empty()) jp.set("bank", bank);
  if (!note.empty()) jp.set("note", note);
  if (trim_ >= 0 && a[size_t(trim_)] != 0) jp.set("level", std::round(double(a[size_t(trim_)]) * 10.0) / 10.0);
  json::Value fx = json::Value::object();
  for (const Mod& m : mods_) {
    if (a[size_t(m.on)] < 0.5f) continue;
    json::Value s = json::Value::object();
    for (size_t k = 0; k < m.info->params.size(); k++) s.set(m.info->params[k].key, num(m.info->params[k], a[size_t(m.first) + k]));
    fx.set(m.info->id, std::move(s));
  }
  jp.set("fx", std::move(fx));
  if (!b.empty() && b != a) {
    json::Value jb = json::Value::object();
    for (const Mod& m : mods_) {
      const bool onA = a[size_t(m.on)] > 0.5f, onB = b[size_t(m.on)] > 0.5f;
      if (!onB) { if (onA) jb.set(m.info->id, false); continue; }
      json::Value s = json::Value::object();
      for (size_t k = 0; k < m.info->params.size(); k++) {
        const size_t q = size_t(m.first) + k;
        if (!onA || a[q] != b[q]) s.set(m.info->params[k].key, num(m.info->params[k], b[q]));
      }
      if (!onA || !s.o.empty()) jb.set(m.info->id, std::move(s));
    }
    if (trim_ >= 0 && b[size_t(trim_)] != a[size_t(trim_)]) jp.set("levelB", std::round(double(b[size_t(trim_)]) * 10.0) / 10.0);
    jp.set("b", std::move(jb));
  }
  return jp;
}

int PatchBank::putUser(const std::string& name, const std::string& note, const std::vector<float>& a, const std::vector<float>& b) {
  Patch p;
  p.name = name; p.bank = "User"; p.note = note; p.user = true;
  p.a = a;
  p.hasB = !b.empty() && b != a;
  p.b = p.hasB ? b : a;
  const int at = find(name);
  if (at >= 0 && patches_[size_t(at)].user) { patches_[size_t(at)] = std::move(p); return at; }
  patches_.push_back(std::move(p));
  return int(patches_.size()) - 1;
}

bool PatchBank::removeUser(int i) {
  if (i < 0 || i >= size() || !patches_[size_t(i)].user) return false;
  patches_.erase(patches_.begin() + i);
  return true;
}

std::string PatchBank::userJson() const {
  json::Value root = json::Value::object();
  root.set("version", 1);
  json::Value list = json::Value::array();
  for (const Patch& p : patches_)
    if (p.user) list.push(toJson(p.name, "", p.note, p.a, p.hasB ? p.b : std::vector<float>{}));
  root.set("patches", std::move(list));
  return json::dump(root, 2, 4);
}

}  // namespace gx
